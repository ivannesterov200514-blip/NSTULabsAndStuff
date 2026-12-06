#include "server_network.h"
#include "commands.h"
#include <iostream>
#include <sys/socket.h>
#include <unistd.h>
#include <vector>
#include <cerrno>

using namespace std;

int recvExact(int client_sc, char* buffer, size_t needed) {
    size_t total = 0;

    while (total < needed) {
        ssize_t received = recv(client_sc, buffer + total, needed - total, 0);

        if (received == -1) {
            if (errno == EINTR) continue;
            cerr << "Ошибка чтения" << endl;
            return -1;
        }

        if (received == 0) {
            if (total == 0) return 0;
            else return -1;
        }

        total += static_cast<size_t>(received);
    }

    return 1;
}

static bool sendExact(int client_sc, const char* buffer, size_t needed) {
    size_t total = 0;

    while (total < needed) {
        ssize_t sent = send(client_sc, buffer + total, needed - total, MSG_NOSIGNAL);

        if (sent == -1 && errno == EINTR) continue;

        if (sent <= 0) {
            cerr << "Failed to send" << endl;
            return false;
        }

        total += static_cast<size_t>(sent);
    }

    return true;
}

void sendFrame(int client_sc, const Frame& frame) {
    vector<uint8_t> bytes = encodeFrame(frame);

    if (!sendExact(client_sc, reinterpret_cast<const char*>(bytes.data()), bytes.size())) {
        throw runtime_error("Failed to send response");
    }
}

void sendFrame(int client_sc, const Frame& frame, uint32_t maxPayload) {
    if (frame.payload.size() > maxPayload) {
        throw RequestError(ErrorCode::MessageTooLarge, "Response too large");
    }

    sendFrame(client_sc, frame);
}

void sendError(int client_sc, uint64_t requestId, uint16_t command, ErrorCode code, const string& message) {
    Frame response = makeErrorResponse(requestId, command, static_cast<uint16_t>(code), message);
    sendFrame(client_sc, response);
}
