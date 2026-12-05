#include <iostream>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <vector>
#include <cstdint>
#include "codec.h"
#include "commands.h"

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

bool sendFrame(int client_sc, const Frame& frame) {
    vector<uint8_t> bytes = encodeFrame(frame);
    return sendExact(client_sc, reinterpret_cast<const char*>(bytes.data()), bytes.size());
}

int main() {    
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

    close(client_sc);
    return 0;
}