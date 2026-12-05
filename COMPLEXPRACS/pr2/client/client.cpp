#include <iostream>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <vector>
#include <cstdint>
#include "codec.h"
#include "commands.h"
#include "protocol.h"

using namespace std;

bool sendExact(int client_sc, const char* buffer, size_t needed) {
    size_t total = 0;

    while (total < needed) {
        ssize_t sent = send(client_sc, buffer + total, needed - total, MSG_NOSIGNAL);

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

bool sendFrame(int client_sc, const Frame& frame) {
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

int main() {
    int client_sc = socket(AF_INET, SOCK_STREAM, 0);

    if (client_sc == -1) {
        cerr << "Socket creation failed" << endl;
        return 1;
    }

    cout << "Socket created successfully" << endl;

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(8080);

    if (inet_pton(AF_INET, "192.168.0.20", &address.sin_addr) != 1) {
        cerr << "Invalid server address" << endl;
        close(client_sc);
        return 1;
    }

    if (connect(client_sc, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == -1) {
        cerr << "Could not connect to server" << endl;
        close(client_sc);
        return 1;
    }

    cout << "Connected to server" << endl;

    uint64_t request_id = 1;
    Frame request = makeHelloRequest(request_id);

    if (!sendFrame(client_sc, request)) {
        cerr << "Failed to send HELLO" << endl;
        close(client_sc);
        return 1;
    }
    cout << "HELLO successful" << endl;

    close(client_sc);
    return 0;
}