#include <iostream>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <vector>
#include <cstdint>
#include <string>
#include <stdexcept>
#include "codec.h"
#include "commands.h"
#include "protocol.h"
#include "client_network.h"
#include "client_commands.h"

using namespace std;

int main(int argc, char* argv[]) {
    if (argc < 4 || string(argv[1]) != "--server") {
        cerr << "Usage: client_app --server <address:port> <command> <args>" << endl;
        return 1;
    }

    string serverAddress = argv[2];
    string commandText = argv[3];
    Command command;

    if (!parseCommand(commandText, command)) {
        cerr << "Unknown command" << endl;
        printCommands();
        return 1;
    }

    vector<string> args(argv + 4, argv + argc);

    size_t colon = serverAddress.rfind(':');

    if (colon == string::npos || colon == 0 || colon == serverAddress.size() - 1) {
        cerr << "Invalid server address" << endl;
        return 1;
    }

    string ip = serverAddress.substr(0, colon);
    string portText = serverAddress.substr(colon + 1);
    int port;

    try {
        size_t pos = 0;
        port = stoi(portText, &pos);

        if (pos != portText.size() || port < 1 || port > 65535) {
            cerr << "Invalid server port" << endl;
            return 1;
        }
    }
    catch (const exception&) {
        cerr << "Invalid server port" << endl;
        return 1;
    }

    int client_sc = socket(AF_INET, SOCK_STREAM, 0);

    if (client_sc == -1) {
        cerr << "Socket creation failed" << endl;
        return 1;
    }

    cout << "Socket created successfully" << endl;

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(static_cast<uint16_t>(port));

    if (inet_pton(AF_INET, ip.c_str(), &address.sin_addr) != 1) {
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

    if (!executeCommand(client_sc, command, args, request_id)) {
        close(client_sc);
        return 1;
    }

    close(client_sc);
    return 0;
}