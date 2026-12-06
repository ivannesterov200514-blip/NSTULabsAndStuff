#include <iostream>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <vector>
#include <cstdint>
#include <string>
#include "codec.h"
#include "commands.h"
#include "protocol.h"

using namespace std;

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

    Frame response;
    if (!sendRequest(client_sc, request, response)) {
        close(client_sc);
        return 1;
    }

    if (response.payload.size() != 1 || response.payload[0] != 1) {
        cerr << "Invalid protocol version" << endl;
        close(client_sc);
        return 1;
    }

    cout << "HELLO successful" << endl;

    close(client_sc);
    return 0;
}