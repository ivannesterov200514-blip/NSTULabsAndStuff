#include "fake_backend.h"
#include "test_process.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <stdexcept>
#include <sys/socket.h>
#include <unistd.h>
#include <utility>

namespace test_support {
namespace {

using Bytes = std::vector<uint8_t>;
constexpr size_t headerSize = 20;
constexpr size_t maxPayload = 1024 * 1024;

uint64_t readNumber(const uint8_t* bytes, size_t size) {
    uint64_t value = 0;
    for (size_t i = 0; i < size; ++i)
        value = (value << 8) | bytes[i];
    return value;
}

void putNumber(Bytes& bytes, uint64_t value, size_t size) {
    for (size_t i = size; i > 0; --i)
        bytes.push_back(static_cast<uint8_t>(value >> ((i - 1) * 8)));
}

void putString(Bytes& bytes, const std::string& value, size_t lengthBytes = 2) {
    putNumber(bytes, value.size(), lengthBytes);
    bytes.insert(bytes.end(), value.begin(), value.end());
}

std::string readShort(const Bytes& data) {
    if (data.size() < 2 || readNumber(data.data(), 2) != data.size() - 2)
        throw std::runtime_error("Invalid TSK1 string");
    return std::string(data.begin() + 2, data.end());
}

bool sendBytes(int fd, const uint8_t* bytes, size_t size) {
    while (size > 0) {
        ssize_t sent = send(fd, bytes, size, MSG_NOSIGNAL);
        if (sent < 0 && errno == EINTR)
            continue;
        if (sent <= 0)
            return false;
        bytes += sent;
        size -= static_cast<size_t>(sent);
    }
    return true;
}

bool receiveBytes(int fd, uint8_t* bytes, size_t size) {
    while (size > 0) {
        ssize_t received = recv(fd, bytes, size, 0);
        if (received < 0 && errno == EINTR)
            continue;
        if (received <= 0)
            return false;
        bytes += received;
        size -= static_cast<size_t>(received);
    }
    return true;
}

Bytes errorPayload(uint16_t code, const std::string& message) {
    Bytes bytes;
    putNumber(bytes, code, 2);
    putString(bytes, message);
    return bytes;
}

Bytes taskPayload(const std::string& id, bool invalidUtf8) {
    Bytes bytes;
    putString(bytes, id);
    putString(bytes, "test");
    putString(bytes, invalidUtf8 ? "\xff" : "payload-" + id, 4);
    bytes.push_back(50);
    bytes.push_back(1);
    putNumber(bytes, 1704067200123ULL, 8);
    putNumber(bytes, 1704067200123ULL, 8);
    putString(bytes, "");
    return bytes;
}

}  // namespace

int Snapshot::count(uint16_t command) const {
    auto entry = counts.find(command);
    return entry == counts.end() ? 0 : entry->second;
}

size_t Snapshot::opened() const {
    return sessions.size();
}

FakeBackend::FakeBackend(std::optional<std::string> token) : token_(std::move(token)) {
    listener_ = listenLoopback(port_);
    try {
        acceptThread_ = std::thread(&FakeBackend::acceptClients, this);
    } catch (...) {
        close(listener_);
        throw;
    }
}

FakeBackend::~FakeBackend() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
        changed_.notify_all();
        for (int fd : clients_)
            shutdown(fd, SHUT_RDWR);
    }
    shutdown(listener_, SHUT_RDWR);
    acceptThread_.join();
    close(listener_);
    for (auto& worker : workers_)
        worker.join();
}

void FakeBackend::faultOnce(uint16_t command, Fault fault) {
    std::lock_guard<std::mutex> lock(mutex_);
    faultCommand_ = command;
    fault_ = fault;
    entered_ = false;
    if (fault == Fault::Gate)
        gateOpen_ = false;
}

void FakeBackend::delayGet(std::chrono::milliseconds delay) {
    std::lock_guard<std::mutex> lock(mutex_);
    getDelay_ = delay;
}

bool FakeBackend::waitUntilEntered(std::chrono::milliseconds timeout) {
    std::unique_lock<std::mutex> lock(mutex_);
    return changed_.wait_for(lock, timeout, [&] { return entered_; });
}

void FakeBackend::releaseGate() {
    std::lock_guard<std::mutex> lock(mutex_);
    gateOpen_ = true;
    changed_.notify_all();
}

Snapshot FakeBackend::snapshot() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return snapshot_;
}

void FakeBackend::acceptClients() {
    while (true) {
        int fd = accept4(listener_, nullptr, nullptr, SOCK_CLOEXEC);
        if (fd < 0) {
            if (errno == EINTR)
                continue;
            return;
        }
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopping_) {
            close(fd);
            return;
        }
        clients_.insert(fd);
        size_t session = snapshot_.opened();
        snapshot_.sessions.emplace_back();
        snapshot_.peak = std::max(snapshot_.peak, static_cast<int>(clients_.size()));
        try {
            workers_.emplace_back([this, fd, session] {
                try {
                    serve(fd, session);
                } catch (const std::exception&) {
                    // Закрываем сессию, чтобы клиент получил транспортную ошибку.
                }
                std::lock_guard<std::mutex> lock(mutex_);
                clients_.erase(fd);
                close(fd);
            });
        } catch (const std::exception&) {
            clients_.erase(fd);
            close(fd);
            return;
        }
    }
}

void FakeBackend::serve(int fd, size_t session) {
    const std::array<uint8_t, 4> magic{'T', 'S', 'K', '1'};
    bool hello = false;
    bool authorized = !token_;
    while (true) {
        std::array<uint8_t, headerSize> header{};
        if (!receiveBytes(fd, header.data(), header.size()))
            return;
        if (!std::equal(magic.begin(), magic.end(), header.begin()) || header[4] != 1 || header[5] != 1)
            return;
        auto command = static_cast<uint16_t>(readNumber(header.data() + 6, 2));
        uint64_t id = readNumber(header.data() + 8, 8);
        size_t len = static_cast<size_t>(readNumber(header.data() + 16, 4));
        if (len > maxPayload)
            return;
        Bytes request(len);
        if (!receiveBytes(fd, request.data(), request.size()))
            return;

        Fault fault = Fault::None;
        std::chrono::milliseconds delay{0};
        {
            std::unique_lock<std::mutex> lock(mutex_);
            snapshot_.counts[command]++;
            snapshot_.sessions[session].push_back(command);
            if (faultCommand_ == command && fault_ != Fault::None) {
                fault = std::exchange(fault_, Fault::None);
                entered_ = true;
                changed_.notify_all();
            }
            if (fault == Fault::Gate)
                changed_.wait_for(lock, 12s, [&] { return gateOpen_ || stopping_; });
            if (stopping_ || fault == Fault::Drop)
                return;
            if (command == Get)
                delay = getDelay_;
            if (fault == Fault::Delay)
                delay = 2200ms;
            if (delay.count() && changed_.wait_for(lock, delay, [&] { return stopping_; }))
                return;
        }

        uint8_t kind = 2;
        Bytes payload;
        if (!hello && command != Hello) {
            kind = 3;
            payload = errorPayload(11, "HELLO required");
        } else if (command == Hello) {
            hello = true;
            payload.push_back(1);
        } else if (command == Auth) {
            authorized = token_ && readShort(request) == *token_;
            if (!authorized) {
                kind = 3;
                payload = errorPayload(5, "Invalid token");
            }
        } else if (command == Ping || command == Quit) {
            // Даже защищённый сервер разрешает PING без авторизации.
        } else if (!authorized) {
            kind = 3;
            payload = errorPayload(4, "Authorization required");
        } else if (command == Stats) {
            payload.resize(6 * 8 + 1, 0);
        } else if (command == Get) {
            payload = taskPayload(readShort(request), fault == Fault::InvalidUtf8);
        } else if (command == Create) {
            putString(payload, "1");
        } else if (command == List) {
            putNumber(payload, 0, 4);
        } else {
            kind = 3;
            payload = errorPayload(3, "Unknown command");
        }

        if (fault == Fault::WrongId)
            id ^= 1;
        if (fault == Fault::TrailingByte)
            payload.push_back(0xff);

        Bytes bytes(magic.begin(), magic.end());
        if (fault == Fault::WrongMagic)
            bytes[0] = 'X';
        bytes.push_back(1);
        bytes.push_back(kind);
        putNumber(bytes, command, 2);
        putNumber(bytes, id, 8);
        putNumber(bytes, payload.size(), 4);

        if (fault == Fault::SlowChunks) {
            if (!sendBytes(fd, bytes.data(), bytes.size()))
                return;
            for (uint8_t byte : payload) {
                std::this_thread::sleep_for(130ms);
                if (!sendBytes(fd, &byte, 1))
                    return;
            }
        } else {
            bytes.insert(bytes.end(), payload.begin(), payload.end());
            if (!sendBytes(fd, bytes.data(), bytes.size()))
                return;
        }
        if (command == Quit)
            return;
    }
}

}  // namespace test_support
