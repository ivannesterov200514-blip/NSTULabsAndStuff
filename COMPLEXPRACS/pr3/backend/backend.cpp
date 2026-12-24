#include "backend.h"
#include <sys/socket.h>
#include <arpa/inet.h>
#include <sys/time.h>
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <cerrno>
#include <stdexcept>
#include <cstdint>
#include "codec.h"
#include <vector>
#include <new>
#include "protocol.h"
#include "commands.h"

const size_t HEADER_SIZE = 20;
const size_t MAX_PAYLOAD_SIZE = 1024 * 1024;

using namespace std;

static sockaddr_in parseServerAddress(const string& serverAddress) {
    size_t colon = serverAddress.rfind(':');

    if (colon == string::npos || colon == 0 || colon == serverAddress.size() - 1) {
        throw invalid_argument("Некорректный адрес сервера");
    }

    string ip = serverAddress.substr(0, colon);
    string portText = serverAddress.substr(colon + 1);
    size_t pos = 0;
    int port = stoi(portText, &pos);

    if (pos != portText.size() || port < 1 || port > 65535) {
        throw invalid_argument("Некорректный порт сервера");
    }

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(static_cast<uint16_t>(port));

    if (inet_pton(AF_INET, ip.c_str(), &address.sin_addr) != 1) {
        throw invalid_argument("Некорректный IPv4-адрес");
    }

    return address;
}

static bool connectWithTimeout(int client_sc, const sockaddr_in& address, int seconds) {
    int flags = fcntl(client_sc, F_GETFL, 0);

    if (flags == -1 || fcntl(client_sc, F_SETFL, flags | O_NONBLOCK) == -1) return false;

    int result = connect(client_sc, reinterpret_cast<const sockaddr*>(&address), sizeof(address));

    if (result == -1 && errno == EINPROGRESS) {
        pollfd socketPoll{};
        socketPoll.fd = client_sc;
        socketPoll.events = POLLOUT;

        result = poll(&socketPoll, 1, seconds * 1000);

        if (result > 0) {
            int error = 0;
            socklen_t errorSize = sizeof(error);

            if (getsockopt(client_sc, SOL_SOCKET, SO_ERROR, &error, &errorSize) == -1 || error != 0)
                result = -1;
            else
                result = 0;
        } else
            result = -1;
    }

    if (fcntl(client_sc, F_SETFL, flags) == -1) return false;

    return result == 0;
}

int openBackendConnection(const string& serverAddress, int connectTimeout, int responseTimeout) {
    if (connectTimeout < 1 || connectTimeout > 300 || responseTimeout < 1 || responseTimeout > 300) {
        throw invalid_argument("Некорректный тайм-аут");
    }

    sockaddr_in address = parseServerAddress(serverAddress);
    int client_sc = socket(AF_INET, SOCK_STREAM, 0);

    if (client_sc == -1) return -1;
    if (!connectWithTimeout(client_sc, address, connectTimeout)) {
        close(client_sc);
        return -1;
    }

    timeval timeout{};
    timeout.tv_sec = responseTimeout;

    if (setsockopt(client_sc, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) == -1 || setsockopt(client_sc, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout)) == -1) {
        close(client_sc);
        return -1;
    }
    return client_sc;
}

static BackendResult sendExact(int client_sc, const uint8_t* buffer, size_t needed) {
    size_t total = 0;

    while (total < needed) {
        ssize_t sent = send(client_sc, buffer + total, needed - total, MSG_NOSIGNAL);
        if (sent == -1) {
            if (errno == EINTR) continue;

            if (errno == EAGAIN || errno == EWOULDBLOCK || errno == ETIMEDOUT)
                return BackendResult::Timeout;

            return BackendResult::Unavailable;
        }
        if (sent == 0) return BackendResult::Unavailable;
        total += static_cast<size_t>(sent);
    }
    return BackendResult::Ok;
}

static BackendResult recvExact(int client_sc, uint8_t* buffer, size_t needed) {
    size_t total = 0;

    while (total < needed) {
        ssize_t received = recv(client_sc, buffer + total, needed - total, 0);
        if (received == -1) {
            if (errno == EINTR) continue;

            if (errno == EAGAIN || errno == EWOULDBLOCK || errno == ETIMEDOUT)
                return BackendResult::Timeout;

            return BackendResult::Unavailable;
        }
        if (received == 0) return BackendResult::Unavailable;
        total += static_cast<size_t>(received);
    }
    return BackendResult::Ok;
}

static BackendResult sendFrame(int client_sc, const Frame& frame) {
    if (frame.payload.size() > MAX_PAYLOAD_SIZE)
        throw invalid_argument("Слишком большой размер сообщения");

    vector<uint8_t> bytes = encodeFrame(frame);
    return sendExact(client_sc, bytes.data(), bytes.size());
}

static BackendResult recvFrame(int client_sc, Frame& frame) {
    vector<uint8_t> bytes(HEADER_SIZE);
    BackendResult result = recvExact(client_sc, bytes.data(), HEADER_SIZE);

    if (result != BackendResult::Ok) return result;

    try {
        FrameHeader header = decodeHeader(bytes);

        if (header.payload_length > MAX_PAYLOAD_SIZE)
            return BackendResult::ProtocolError;

        bytes.resize(HEADER_SIZE + header.payload_length);

        if (header.payload_length > 0) {
            result = recvExact(client_sc, bytes.data() + HEADER_SIZE, header.payload_length);
            if (result != BackendResult::Ok) return result;
        }
        frame = decodeFrame(bytes);

        return BackendResult::Ok;
    } catch (const bad_alloc&) {
        throw;
    } catch (const exception&) {
        return BackendResult::ProtocolError;
    }
}

static bool isValidWireTask(const WireTask& task) {
    return !task.id.empty() && !task.type.empty() && task.priority <= 100 && task.status >= 1 && task.status <= 5;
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
                if (readShortString(response.payload, pos).empty())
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

            case Command::Stats:
                for (int i = 0; i < 6; i++)
                    readU64(response.payload, pos);

                if (readBool(response.payload, pos)) {
                    if (readU8(response.payload, pos) > 100)
                        return false;
                }
                break;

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

BackendResult sendRequest(int client_sc, const Frame& request, Frame& response) {
    BackendResult result = sendFrame(client_sc, request);

    if (result != BackendResult::Ok) return result;
    result = recvFrame(client_sc, response);
    if (result != BackendResult::Ok) return result;

    if (response.header.command != request.header.command || response.header.request_id != request.header.request_id)
        return BackendResult::ProtocolError;

    if (response.header.message_type != static_cast<uint8_t>(MessageType::Response) && response.header.message_type != static_cast<uint8_t>(MessageType::Error))
        return BackendResult::ProtocolError;

    if (response.header.message_type == static_cast<uint8_t>(MessageType::Error)) {
        try {
            size_t pos = 0;
            readU16(response.payload, pos);
            readShortString(response.payload, pos);

            if (pos != response.payload.size())
                return BackendResult::ProtocolError;

        } catch (const bad_alloc&) {
            throw;
        } catch (const exception&) {
            return BackendResult::ProtocolError;
        }
    }
    if (response.header.message_type == static_cast<uint8_t>(MessageType::Response) && !isValidResponsePayload(response))
        return BackendResult::ProtocolError;
        
    return BackendResult::Ok;
}

BackendResult backendHello(int client_sc, uint64_t requestID) {
    Frame request = makeHelloRequest(requestID);
    Frame response;
    BackendResult result = sendRequest(client_sc, request, response);

    if (result != BackendResult::Ok) return result;
    if (response.header.message_type != static_cast<uint8_t>(MessageType::Response))
        return BackendResult::ProtocolError;

    if (response.payload.size() != 1 || response.payload[0] != 1)
        return BackendResult::ProtocolError;

    return BackendResult::Ok;
}

BackendResult backendAuth(int client_sc, uint64_t requestID, const string& token) {
    Frame request = makeAuthRequest(requestID, token);
    Frame response;
    BackendResult result = sendRequest(client_sc, request, response);

    if (result != BackendResult::Ok) return result;
    if (response.header.message_type == static_cast<uint8_t>(MessageType::Error))
        return BackendResult::Unavailable;

    if (!response.payload.empty())
        return BackendResult::ProtocolError;

    return BackendResult::Ok;
}

BackendResult backendPing(int client_sc, uint64_t requestID) {
    Frame request = makePingRequest(requestID);
    Frame response;
    BackendResult result = sendRequest(client_sc, request, response);

    if (result != BackendResult::Ok) return result;
    if (response.header.message_type == static_cast<uint8_t>(MessageType::Error))
        return BackendResult::Unavailable;

    if (!response.payload.empty())
        return BackendResult::ProtocolError;

    return BackendResult::Ok;
}

BackendResult openReadyConnection(const string& serverAddress, int connectTimeout, int responseTimeout, const string& token, int& client_sc) {
    client_sc = -1;
    int fd = openBackendConnection(serverAddress, connectTimeout, responseTimeout);
    if (fd == -1) return BackendResult::Unavailable;

    try {
        BackendResult result = backendHello(fd, 1);
        if (result == BackendResult::Ok && !token.empty())
            result = backendAuth(fd, 2, token);

        if (result == BackendResult::Ok)
            result = backendPing(fd, 3);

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

bool setBackendTimeout(int fd, int milliseconds) {
    timeval timeout{};
    timeout.tv_sec = milliseconds / 1000;
    timeout.tv_usec = (milliseconds % 1000) * 1000;
    return setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) == 0 && setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout)) == 0;
}