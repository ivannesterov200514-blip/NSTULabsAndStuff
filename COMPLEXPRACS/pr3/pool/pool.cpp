#include "pool.h"
#include <unistd.h>
#include <stdexcept>
#include "../logs/logg.h"

ConnectionPool::ConnectionPool(const PoolConfig& config) : config(config) {
    if (config.minConnections == 0 || config.minConnections > config.maxConnections)
        throw invalid_argument("Некорректный размер пула");
    available.reserve(config.maxConnections);

    if (config.healthInterval <= 0 || config.idleTimeout <= 0)
        throw invalid_argument("Некорректные интервалы пула");
    try {
        for (size_t i = 0; i < config.minConnections; i++) {
            int fd = -1;
            BackendResult result = openReadyConnection(config.serverIpAddress, config.connectTimeout, config.responseTimeout, config.token, fd);

            if (result != BackendResult::Ok) break;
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
    if (stopping) return;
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

        if (index == available.size()) break;

        IdleConnection connection = available[index];
        available.erase(available.begin() + index);
        lock.unlock();
        BackendResult result;

        try {
            result = backendPing(connection.fd, 1);
        } catch (...) {
            result = BackendResult::Unavailable;
        }

        lock.lock();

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
            result = openReadyConnection(config.serverIpAddress, config.connectTimeout, config.responseTimeout, config.token, fd);
        } catch (...) {
            result = BackendResult::Unavailable;
        }

        lock.lock();

        if (result != BackendResult::Ok || stopping) {
            if (fd != -1) close(fd);
            totalConnections--;
            cv.notify_all();
            return;
        }

        auto now = chrono::steady_clock::now();
        available.push_back({fd, now, now});
        cv.notify_all();
    }
}

BackendResult ConnectionPool::acquire(int& fd) {
    fd = -1;
    unique_lock<mutex> lock(mtx);

    if (stopping) return BackendResult::Unavailable;
    if (available.empty() && totalConnections >= config.maxConnections) {
        if (waitingRequests >= config.maxWaiters)
            return BackendResult::PoolExhausted;

        waitingRequests++;

        bool ready = cv.wait_for(lock, chrono::milliseconds(config.acquireTimeout), [this]() {
            return stopping || !available.empty() || totalConnections < config.maxConnections;
        });

        waitingRequests--;
        cv.notify_all();
        if (!ready) return BackendResult::PoolExhausted;
        if (stopping) return BackendResult::Unavailable;
    }

    if (!available.empty()) {
        fd = available.back().fd;
        available.pop_back();

        return BackendResult::Ok;
    }

    totalConnections++;
    lock.unlock();

    BackendResult result;

    try {
        result = openReadyConnection(config.serverIpAddress, config.connectTimeout, config.responseTimeout, config.token, fd);
    } catch (...) {
        lock.lock();
        totalConnections--;
        cv.notify_all();
        throw;
    }

    lock.lock();

    if (result != BackendResult::Ok || stopping) {
        if (fd != -1) close(fd);
        fd = -1;

        totalConnections--;
        cv.notify_all();
        if (stopping) return BackendResult::Unavailable;

        return result;
    }
    return BackendResult::Ok;
}

void ConnectionPool::release(int fd, bool healthy) {
    if (fd == -1) return;
    lock_guard<mutex> lock(mtx);

    if (!healthy || stopping) {
        close(fd);
        totalConnections--;
    } else {
        auto now = chrono::steady_clock::now();
        available.push_back({fd, now, now});
    }
    cv.notify_all();
}

void ConnectionPool::shutdown() {
    unique_lock<mutex> lock(mtx);
    stopping = true;

    for (const auto& connection : available)
        close(connection.fd);

    totalConnections -= available.size();
    available.clear();
    cv.notify_all();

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
        if (stopping || available.empty()) return false;
        fd = available.back().fd;
        available.pop_back();
    }

    bool healthy = false;

    try {
        if (setBackendTimeout(fd, 1000)) {
            healthy = backendPing(fd, 1) == BackendResult::Ok;
            if (healthy)
                healthy = setBackendTimeout(fd, config.responseTimeout * 1000);
        }
    } catch (...) {
        healthy = false;
    }
    release(fd, healthy);
    return healthy;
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
    try {
        result = sendRequest(fd, request, response);
    } catch (...) {
        release(fd, false);
        recordBackendLog(BackendResult::Unavailable, fd, waitMs);
        throw;
    }

    release(fd, result == BackendResult::Ok);
    recordBackendLog(result, fd, waitMs);
    return result;
}

ConnectionPool::~ConnectionPool() {
    shutdown();
}