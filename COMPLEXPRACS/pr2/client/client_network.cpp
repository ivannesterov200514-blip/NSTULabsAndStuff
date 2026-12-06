#include "client_network.h"
#include "protocol.h"
#include <iostream>
#include <sys/socket.h>
#include <unistd.h>
#include <vector>
#include <cerrno>
#include <stdexcept>

using namespace std;

bool sendExact(int client_sc, const char* buffer, size_t needed) {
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

int recvExact(int client_sc, char* buffer, size_t needed) {
    size_t total = 0;

    while (total < needed) {
        ssize_t received = recv(client_sc, buffer + total, needed - total, 0);

        if (received == -1) {
            if (errno == EINTR) continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK) cerr << "Response timeout" << endl;
            else cerr << "Ошибка чтения" << endl;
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

bool sendFrame(int client_sc, const Frame& frame) {
    if (frame.payload.size() > 1024 * 1024) {
        cerr << "Request payload too large" << endl;
        return false;
    }

    vector<uint8_t> bytes = encodeFrame(frame);
    return sendExact(client_sc, reinterpret_cast<const char*>(bytes.data()), bytes.size());
}

bool recvFrame(int client_sc, Frame& frame) {
    char buffer[20];
    if (recvExact(client_sc, buffer, 20) != 1) return false;

    vector<uint8_t> headerBytes(buffer, buffer + 20);
    frame.header = decodeHeader(headerBytes);

    if (frame.header.payload_length > 1024 * 1024) return false;

    vector<char> payload(frame.header.payload_length);
    if (!payload.empty()) {
        if (recvExact(client_sc, payload.data(), payload.size()) != 1) {
            return false;
        }
    }

    headerBytes.insert(headerBytes.end(), payload.begin(), payload.end());
    frame = decodeFrame(headerBytes);

    return true;
}

void printError(const Frame& frame) {
    size_t pos = 0;
    uint16_t error_code = readU16(frame.payload, pos);
    string error_message = readShortString(frame.payload, pos);
    if (pos != frame.payload.size()) throw invalid_argument("Invalid error response");
    cerr << "Server error " << error_code << ": " << error_message << endl;
}

bool sendRequest(int client_sc, const Frame& request, Frame& response) {
    try {
        if (!sendFrame(client_sc, request)) {
            cerr << "Failed to send request" << endl;
            return false;
        }

        if (!recvFrame(client_sc, response)) {
            cerr << "Failed to receive response" << endl;
            return false;
        }

        if (response.header.command != request.header.command || response.header.request_id != request.header.request_id) {
            cerr << "Invalid response: command or request ID does not match" << endl;
            return false;
        }

        if (response.header.message_type == static_cast<uint8_t>(MessageType::Error)) {
            printError(response);
            return false;
        }

        if (response.header.message_type != static_cast<uint8_t>(MessageType::Response)) {
            cerr << "Invalid response type" << endl;
            return false;
        }

        return true;
    }
    catch (const exception& e) {
        cerr << "Invalid server response: " << e.what() << endl;
        return false;
    }
}
