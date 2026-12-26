#include "backend.h"
#include <sys/socket.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <poll.h>
#include <cerrno>
#include <stdexcept>
#include <cstdint>
#include <vector>
#include <new>
#include <algorithm>
#include <nlohmann/json.hpp>
#include "protocol.h"
#include "commands.h"

using namespace std;

const size_t HEADER_SIZE = 20;
const size_t MAX_PAYLOAD_SIZE = 1024 * 1024;

static sockaddr_in parseServerAddress(const string& serverAddress) {
    size_t colon = serverAddress.rfind(':');

    if (colon == string::npos || colon == 0 || colon == serverAddress.size() - 1)
        throw invalid_argument("Некорректный адрес сервера");

    string ip = serverAddress.substr(0, colon);
    string portText = serverAddress.substr(colon + 1);

    for (char c : portText) {
        if (c < '0' || c > '9')
            throw invalid_argument("Некорректный порт сервера");
    }

    int port = stoi(portText);

    if (port < 1 || port > 65535)
        throw invalid_argument("Некорректный порт сервера");

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(static_cast<uint16_t>(port));

    if (inet_pton(AF_INET, ip.c_str(), &address.sin_addr) != 1)
        throw invalid_argument("Некорректный IPv4-адрес");

    return address;
}

// Ожидание готовности сокета до указанного момента времени
static BackendResult waitSocket(int fd, short events, BackendDeadline deadline, const atomic<bool>* cancelled) {
    while (true) {
        if (cancelled != nullptr && cancelled->load())
            return BackendResult::Unavailable;

        auto now = chrono::steady_clock::now();

        if (now >= deadline)
            return BackendResult::Timeout;

        auto remaining = chrono::ceil<chrono::milliseconds>(deadline - now).count();

        // Периодически проверяем, не завершает ли сервер работу
        if (cancelled != nullptr && remaining > 100)
            remaining = 100;

        pollfd socketPoll{};
        socketPoll.fd = fd;
        socketPoll.events = events;

        int result = poll(&socketPoll, 1, static_cast<int>(remaining));

        if (result == -1) {
            if (errno == EINTR)
                continue;

            return BackendResult::Unavailable;
        }

        if (result == 0)
            continue;

        if (socketPoll.revents & POLLNVAL)
            return BackendResult::Unavailable;

        if (socketPoll.revents & (events | POLLERR | POLLHUP))
            return BackendResult::Ok;
    }
}

static BackendResult connectWithTimeout(int client_sc, const sockaddr_in& address, BackendDeadline deadline, const atomic<bool>* cancelled) {
    if (cancelled != nullptr && cancelled->load())
        return BackendResult::Unavailable;

    if (chrono::steady_clock::now() >= deadline)
        return BackendResult::Timeout;

    int result = connect(client_sc, reinterpret_cast<const sockaddr*>(&address), sizeof(address));

    if (result == 0)
        return BackendResult::Ok;

    if (errno == ETIMEDOUT)
        return BackendResult::Timeout;

    if (errno != EINPROGRESS && errno != EINTR)
        return BackendResult::Unavailable;

    BackendResult waitResult = waitSocket(client_sc, POLLOUT, deadline, cancelled);

    if (waitResult != BackendResult::Ok)
        return waitResult;

    int error = 0;
    socklen_t errorSize = sizeof(error);

    if (getsockopt(client_sc, SOL_SOCKET, SO_ERROR, &error, &errorSize) == -1)
        return BackendResult::Unavailable;

    if (error == ETIMEDOUT)
        return BackendResult::Timeout;

    if (error != 0)
        return BackendResult::Unavailable;

    return BackendResult::Ok;
}

static BackendResult sendExact(int client_sc, const uint8_t* buffer, size_t needed, BackendDeadline deadline, const atomic<bool>* cancelled) {
    size_t total = 0;

    while (total < needed) {
        BackendResult result = waitSocket(client_sc, POLLOUT, deadline, cancelled);

        if (result != BackendResult::Ok)
            return result;

        ssize_t sent = send(client_sc, buffer + total, needed - total, MSG_NOSIGNAL);

        if (sent == -1) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
                continue;

            if (errno == ETIMEDOUT)
                return BackendResult::Timeout;

            return BackendResult::Unavailable;
        }

        if (sent == 0)
            return BackendResult::Unavailable;

        total += static_cast<size_t>(sent);
    }

    return BackendResult::Ok;
}

static BackendResult recvExact(int client_sc, uint8_t* buffer, size_t needed, BackendDeadline deadline, const atomic<bool>* cancelled) {
    size_t total = 0;

    while (total < needed) {
        BackendResult result = waitSocket(client_sc, POLLIN, deadline, cancelled);

        if (result != BackendResult::Ok)
            return result;

        ssize_t received = recv(client_sc, buffer + total, needed - total, 0);

        if (received == -1) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
                continue;

            if (errno == ETIMEDOUT)
                return BackendResult::Timeout;

            return BackendResult::Unavailable;
        }
        if (received == 0)
            return BackendResult::Unavailable;

        total += static_cast<size_t>(received);
    }

    return BackendResult::Ok;
}

static BackendResult sendFrame(int client_sc, const Frame& frame, BackendDeadline deadline, const atomic<bool>* cancelled) {
    if (frame.payload.size() > MAX_PAYLOAD_SIZE)
        throw invalid_argument("Слишком большой размер сообщения");

    vector<uint8_t> bytes = encodeFrame(frame);

    return sendExact(client_sc, bytes.data(), bytes.size(), deadline, cancelled);
}

static BackendResult recvFrame(int client_sc, Frame& frame, BackendDeadline deadline, const atomic<bool>* cancelled) {
    vector<uint8_t> bytes(HEADER_SIZE);

    BackendResult result = recvExact(client_sc, bytes.data(), HEADER_SIZE, deadline, cancelled);

    if (result != BackendResult::Ok)
        return result;

    try {
        FrameHeader header = decodeHeader(bytes);

        if (header.version != 1 || header.payload_length > MAX_PAYLOAD_SIZE)
            return BackendResult::ProtocolError;

        bytes.resize(HEADER_SIZE + header.payload_length);

        if (header.payload_length > 0) {
            result = recvExact(client_sc, bytes.data() + HEADER_SIZE, header.payload_length, deadline, cancelled);

            if (result != BackendResult::Ok)
                return result;
        }

        frame = decodeFrame(bytes);
        return BackendResult::Ok;

    } catch (const bad_alloc&) {
        throw;
    } catch (const exception&) {
        return BackendResult::ProtocolError;
    }
}

static bool isValidWireID(const string& id) {
    if (id.empty() || id.size() > 20)
        return false;

    for (char c : id) {
        if (c < '0' || c > '9')
            return false;
    }
    try {
        stoull(id);
    } catch (const exception&) {
        return false;
    }

    return true;
}

static bool isValidUtf8(const string& text) {
    try {
        nlohmann::json(text).dump();
        return true;
    } catch (const nlohmann::json::exception&) {
        return false;
    }
}

static size_t countUtf8Characters(const string& text) {
    size_t count = 0;

    for (unsigned char c : text) {
        if ((c & 0xC0) != 0x80)
            count++;
    }

    return count;
}

static bool isValidWireTask(const WireTask& task) {
    if (!isValidWireID(task.id) || task.type.empty())
        return false;

    if (task.priority > 100 || task.status < 1 || task.status > 5)
        return false;

    if (!isValidUtf8(task.type) || !isValidUtf8(task.payload) || !isValidUtf8(task.error))
        return false;

    if (countUtf8Characters(task.type) > 64)
        return false;

    // Максимальная дата для четырехзначного года RFC 3339
    const uint64_t maxTimestamp = 253402300799999ULL;

    if (task.created_at > maxTimestamp || task.updated_at > maxTimestamp)
        return false;

    if (task.status == 4 && (task.error.empty() || countUtf8Characters(task.error) > 512))
        return false;

    if (task.status != 4 && !task.error.empty())
        return false;

    return true;
}

static bool isValidResponsePayload(const Frame& response) {
    size_t pos = 0;

    try {
        switch (static_cast<Command>(response.header.command)) {
            case Command::Hello:
                if (readU8(response.payload, pos) != 1)
                    return false;
                break;

            case Command::Auth:
            case Command::Ping:
            case Command::Quit:
                break;

            case Command::Create:
                if (!isValidWireID(readShortString(response.payload, pos)))
                    return false;
                break;

            case Command::Get:
            case Command::StartNext:
            case Command::Complete:
            case Command::Fail:
            case Command::Cancel:
                if (!isValidWireTask(readTask(response.payload, pos)))
                    return false;
                break;

            case Command::List: {
                uint32_t count = readU32(response.payload, pos);

                for (uint32_t i = 0; i < count; i++) {
                    if (!isValidWireTask(readTask(response.payload, pos)))
                        return false;
                }

                break;
            }

            case Command::Stats: {
                uint64_t total = readU64(response.payload, pos);
                uint64_t queued = readU64(response.payload, pos);
                uint64_t remaining = total;

                if (queued > remaining)
                    return false;

                remaining -= queued;

                for (int i = 0; i < 4; i++) {
                    uint64_t count = readU64(response.payload, pos);

                    if (count > remaining)
                        return false;

                    remaining -= count;
                }

                if (remaining != 0)
                    return false;

                uint8_t hasPriority = readU8(response.payload, pos);

                if (hasPriority > 1 || (hasPriority == 1) != (queued > 0))
                    return false;

                if (hasPriority == 1 && readU8(response.payload, pos) > 100)
                    return false;

                break;
            }

            default:
                return false;
        }

    } catch (const bad_alloc&) {
        throw;
    } catch (const exception&) {
        return false;
    }

    return pos == response.payload.size();
}

BackendResult sendRequest(int client_sc, const Frame& request, Frame& response, int readMs, int writeMs, BackendDeadline deadline, const atomic<bool>* cancelled) {
    auto writeDeadline = min(deadline, chrono::steady_clock::now() + chrono::milliseconds(writeMs));

    BackendResult result = sendFrame(client_sc, request, writeDeadline, cancelled);

    if (result != BackendResult::Ok)
        return result;

    auto readDeadline = min(deadline, chrono::steady_clock::now() + chrono::milliseconds(readMs));

    result = recvFrame(client_sc, response, readDeadline, cancelled);

    if (result != BackendResult::Ok)
        return result;

    if (response.header.command != request.header.command || response.header.request_id != request.header.request_id)
        return BackendResult::ProtocolError;

    if (response.header.message_type == static_cast<uint8_t>(MessageType::Response)) {
        if (!isValidResponsePayload(response))
            return BackendResult::ProtocolError;

    } else if (response.header.message_type == static_cast<uint8_t>(MessageType::Error)) {
        try {
            size_t pos = 0;

            uint16_t code = readU16(response.payload, pos);
            string message = readShortString(response.payload, pos);

            if (pos != response.payload.size() || !isValidUtf8(message))
                return BackendResult::ProtocolError;

            if (code < 1 || code > 12)
                return BackendResult::ProtocolError;

            if (code >= 1 && code <= 3)
                return BackendResult::ProtocolError;

            if (code == 4 || code == 5)
                return BackendResult::Unavailable;

            if (code == 8 && request.header.command != static_cast<uint16_t>(Command::StartNext))
                return BackendResult::ProtocolError;

        } catch (const bad_alloc&) {
            throw;
        } catch (const exception&) {
            return BackendResult::ProtocolError;
        }
    } else {
        return BackendResult::ProtocolError;
    }
    return BackendResult::Ok;
}

static BackendResult executeHandshake(int fd, const Frame& request, int readMs, int writeMs, BackendDeadline deadline, const atomic<bool>* cancelled) {
    Frame response;
    BackendResult result = sendRequest(fd, request, response, readMs, writeMs, deadline, cancelled);

    if (result != BackendResult::Ok)
        return result;

    if (response.header.message_type != static_cast<uint8_t>(MessageType::Response))
        return BackendResult::Unavailable;

    return BackendResult::Ok;
}

BackendResult backendPing(int client_sc, uint64_t requestID, int readMs, int writeMs, BackendDeadline deadline, const atomic<bool>* cancelled) {
    Frame request = makePingRequest(requestID);

    return executeHandshake(client_sc, request, readMs, writeMs, deadline, cancelled);
}

BackendResult openReadyConnection(const string& serverAddress, int connectTimeout, int readTimeout, int writeTimeout, const string& token, int& client_sc, BackendDeadline deadline, const atomic<bool>* cancelled) {
    client_sc = -1;

    if (connectTimeout < 1 || connectTimeout > 300 || readTimeout < 1 || readTimeout > 300 || writeTimeout < 1 || writeTimeout > 300)
        throw invalid_argument("Некорректный тайм-аут");

    sockaddr_in address = parseServerAddress(serverAddress);
    int fd = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK, 0);

    if (fd == -1)
        return BackendResult::Unavailable;

    try {
        auto connectDeadline = min(deadline, chrono::steady_clock::now() + chrono::seconds(connectTimeout));

        BackendResult result = connectWithTimeout(fd, address, connectDeadline, cancelled);

        int readMs = readTimeout * 1000;
        int writeMs = writeTimeout * 1000;

        if (result == BackendResult::Ok)
            result = executeHandshake(fd, makeHelloRequest(1), readMs, writeMs, deadline, cancelled);

        if (result == BackendResult::Ok && !token.empty())
            result = executeHandshake(fd, makeAuthRequest(2, token), readMs, writeMs, deadline, cancelled);

        if (result == BackendResult::Ok && token.empty())
            result = executeHandshake(fd, makeStatsRequest(2), readMs, writeMs, deadline, cancelled);

        if (result == BackendResult::Ok)
            result = backendPing(fd, 3, readMs, writeMs, deadline, cancelled);

        if (result != BackendResult::Ok) {
            close(fd);
            return result;
        }
        client_sc = fd;
        return BackendResult::Ok;

    } catch (...) {
        close(fd);
        throw;
    }
}