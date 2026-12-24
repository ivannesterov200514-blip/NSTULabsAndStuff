#include "pool.h"
#include <unistd.h>
#include <stdexcept>
#include "../logs/logg.h"
#include <sys/socket.h>
#include "protocol.h"

ConnectionPool::ConnectionPool(const PoolConfig& config) : config(config) {
    if (config.minConnections == 0 || config.minConnections > config.maxConnections)
        throw invalid_argument("Некорректный размер пула");
    if (config.healthInterval <= 0 || config.idleTimeout <= 0 || config.acquireTimeout <= 0)
        throw invalid_argument("Некорректные интервалы пула");

    available.reserve(config.maxConnections);
    busyConnections.reserve(config.maxConnections);

    try {
        for (size_t i = 0; i < config.minConnections; i++) {
            int fd = -1;

            BackendResult result = openConnection(fd);

            if (result != BackendResult::Ok)
                break;

            auto now = chrono::steady_clock::now();

            available.push_back({fd, now, now});
            totalConnections++;
        }
        worker = thread(&ConnectionPool::maintenanceLoop, this);
    } catch (...) {
        for (const auto& connection : available)
            close(connection.fd);

        throw;
    }
}

BackendResult ConnectionPool::openConnection(int& fd, BackendDeadline deadline) {
    return openReadyConnection(config.serverIpAddress, config.connectTimeout, config.readTimeout, config.writeTimeout, config.token, fd, deadline, &cancelOpening);
}

void ConnectionPool::maintenanceLoop() {
    while (true) {
        {
            unique_lock<mutex> lock(mtx);
            if (cv.wait_for(lock, chrono::seconds(1), [this]() { return stopping; }))
                return;
        }
        checkIdleConnections();
        checkConnectionsHealth();
        restoreConnections();
    }
}

void ConnectionPool::checkIdleConnections() {
    lock_guard<mutex> lock(mtx);

    if (stopping)
        return;

    auto now = chrono::steady_clock::now();

    for (size_t i = 0; i < available.size();) {
        if (now - available[i].idleSince >= chrono::seconds(config.idleTimeout)) {
            close(available[i].fd);
            available.erase(available.begin() + i);
            totalConnections--;
            cv.notify_all();
        } else {
            i++;
        }
    }
}

void ConnectionPool::checkConnectionsHealth() {
    unique_lock<mutex> lock(mtx);
    size_t count = available.size();

    for (size_t i = 0; i < count && !stopping; i++) {
        auto now = chrono::steady_clock::now();
        size_t index = 0;

        while (index < available.size() && now - available[index].lastChecked < chrono::seconds(config.healthInterval))
            index++;

        if (index == available.size())
            break;

        IdleConnection connection = available[index];
        available.erase(available.begin() + index);
        busyConnections.push_back(connection.fd);

        lock.unlock();
        BackendResult result;

        try {
            result = backendPing(connection.fd, 1, config.readTimeout * 1000, config.writeTimeout * 1000);
        } catch (...) {
            result = BackendResult::Unavailable;
        }

        lock.lock();
        removeBusyConnection(connection.fd);

        if (result == BackendResult::Ok && !stopping) {
            connection.lastChecked = chrono::steady_clock::now();
            available.push_back(connection);
        } else {
            close(connection.fd);
            totalConnections--;
        }
        cv.notify_all();
    }
}

void ConnectionPool::restoreConnections() {
    unique_lock<mutex> lock(mtx);

    while (!stopping && totalConnections < config.minConnections) {
        totalConnections++;
        lock.unlock();
        int fd = -1;
        BackendResult result;

        try {
            result = openConnection(fd);
        } catch (...) {
            result = BackendResult::Unavailable;
        }

        lock.lock();

        if (result != BackendResult::Ok || stopping) {
            if (fd != -1)
                close(fd);

            totalConnections--;
            cv.notify_all();

            return;
        }

        auto now = chrono::steady_clock::now();

        available.push_back({fd, now, now});
        cv.notify_all();
    }
}

bool ConnectionPool::removeBusyConnection(int fd) {
    for (size_t i = 0; i < busyConnections.size(); i++) {
        if (busyConnections[i] == fd) {
            busyConnections.erase(busyConnections.begin() + i);
            return true;
        }
    }

    return false;
}

BackendResult ConnectionPool::acquire(int& fd) {
    fd = -1;
    // общий срок ожидания соединения
    auto deadline = chrono::steady_clock::now() + chrono::milliseconds(config.acquireTimeout);

    unique_lock<mutex> lock(mtx);

    if (stopping)
        return BackendResult::Unavailable;

    if (available.empty() && totalConnections >= config.maxConnections) {
        if (waitingRequests >= config.maxWaiters)
            return BackendResult::PoolExhausted;

        waitingRequests++;

        bool ready = cv.wait_until(lock, deadline, [this]() {
            return stopping || !available.empty() || totalConnections < config.maxConnections;
        });

        waitingRequests--;

        cv.notify_all();

        if (stopping)
            return BackendResult::Unavailable;

        if (!ready)
            return BackendResult::PoolExhausted;
    }

    if (chrono::steady_clock::now() >= deadline)
        return BackendResult::PoolExhausted;

    if (!available.empty()) {
        fd = available.back().fd;
        available.pop_back();
        busyConnections.push_back(fd);

        return BackendResult::Ok;
    }
    totalConnections++;
    lock.unlock();
    BackendResult result;

    try {
        result = openConnection(fd, deadline);

    } catch (...) {
        lock.lock();
        totalConnections--;
        cv.notify_all();
        throw;
    }

    lock.lock();

    bool expired = chrono::steady_clock::now() >= deadline;

    if (result != BackendResult::Ok || stopping || expired) {
        if (fd != -1)
            close(fd);

        fd = -1;
        totalConnections--;
        cv.notify_all();

        if (stopping)
            return BackendResult::Unavailable;

        if (expired)
            return BackendResult::PoolExhausted;

        return result;
    }

    busyConnections.push_back(fd);

    return BackendResult::Ok;
}

void ConnectionPool::release(int fd, bool healthy) {
    if (fd == -1)
        return;

    lock_guard<mutex> lock(mtx);

    if (!removeBusyConnection(fd))
        return;

    if (!healthy || stopping) {
        close(fd);
        totalConnections--;

    } else {
        auto now = chrono::steady_clock::now();
        available.push_back({fd, now, now});
    }
    cv.notify_all();
}

void ConnectionPool::shutdown(int timeout) {
    unique_lock<mutex> lock(mtx);

    stopping = true;
    cancelOpening.store(true);

    for (const auto& connection : available)
        close(connection.fd);
    totalConnections -= available.size();
    available.clear();
    cv.notify_all();

    bool finished = cv.wait_for(lock, chrono::seconds(timeout), [this]() {
        return totalConnections == 0 && waitingRequests == 0;
    });
    if (!finished) {
        for (int fd : busyConnections)
            ::shutdown(fd, SHUT_RDWR);
    }

    lock.unlock();

    if (worker.joinable())
        worker.join();

    lock.lock();

    cv.wait(lock, [this]() {
        return totalConnections == 0 && waitingRequests == 0;
    });
}

size_t ConnectionPool::readyCount() {
    lock_guard<mutex> lock(mtx);
    return available.size();
}

bool ConnectionPool::isReady() {
    int fd = -1;

    {
        lock_guard<mutex> lock(mtx);

        if (stopping || available.empty()) {
            recordBackendLog(BackendResult::Unavailable, -1, 0);
            return false;
        }

        fd = available.back().fd;

        available.pop_back();
        busyConnections.push_back(fd);
    }

    BackendResult result;

    try {
        auto deadline = chrono::steady_clock::now() + chrono::seconds(1);
        result = backendPing(fd, 1, 1000, 1000, deadline);

    } catch (...) {
        result = BackendResult::Unavailable;
    }

    release(fd, result == BackendResult::Ok);

    recordBackendLog(result, fd, 0);

    return result == BackendResult::Ok;
}

BackendResult ConnectionPool::execute(const Frame& request, Frame& response) {
    int fd = -1;

    auto start = chrono::steady_clock::now();

    BackendResult result = acquire(fd);

    long long waitMs = chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now() - start).count();

    if (result != BackendResult::Ok) {
        recordBackendLog(result, -1, waitMs);
        return result;
    }
    bool healthy = false;

    try {
        result = sendRequest(fd, request, response, config.readTimeout * 1000, config.writeTimeout * 1000);
        healthy = result == BackendResult::Ok;
        if (healthy && response.header.message_type == static_cast<uint8_t>(MessageType::Error)) {
            size_t pos = 0;

            if (readU16(response.payload, pos) == 12)
                healthy = false;
        }

    } catch (...) {
        release(fd, false);

        recordBackendLog(BackendResult::Unavailable, fd, waitMs);

        throw;
    }

    release(fd, healthy);

    recordBackendLog(result, fd, waitMs);

    return result;
}

ConnectionPool::~ConnectionPool() {
    shutdown();
}