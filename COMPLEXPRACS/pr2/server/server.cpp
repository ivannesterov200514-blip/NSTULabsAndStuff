#include "server_client.h"
#include "server_utils.h"
#include <iostream>
#include <sys/socket.h>
#include <netinet/in.h>
#include <unistd.h>
#include <string>
#include <thread>
#include <mutex>
#include <functional>
#include <fstream>
#include <unordered_set>

using namespace std;

int main(int argc, char* argv[]) {
    bool protectedMode = false;
    unordered_set<string> allowedTokens;

    if (argc == 3 && string(argv[1]) == "--protected") {
        protectedMode = true;
        ifstream tokenFile(argv[2]);

        if (!tokenFile.is_open()) {
            cerr << "Failed to open token file" << endl;
            return 1;
        }

        string token;

        while (getline(tokenFile, token)) {
            if (!token.empty() && token.back() == '\r') token.pop_back();
            if (token.empty() || token[0] == '#') continue;

            if (token.size() > 65535 || !isValidUtf8(token)) {
                cerr << "Invalid token file" << endl;
                return 1;
            }

            allowedTokens.insert(token);
        }

        if (allowedTokens.empty()) {
            cerr << "Token file is empty" << endl;
            return 1;
        }
    }
    else if (argc != 1 && !(argc == 2 && string(argv[1]) == "--open")) {
        cerr << "Usage: ./server_app [--open | --protected tokens.txt]" << endl;
        return 1;
    }

    int server_sc = socket(AF_INET, SOCK_STREAM, 0);

    if (server_sc == -1) {
        cerr << "Socket creation failed" << endl;
        return 1;
    }

    cout << "Socket created successfully" << endl;

    int reuse = 1;

    if (setsockopt(server_sc, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) == -1) {
        cerr << "Failed to set socket options" << endl;
        close(server_sc);
        return 1;
    }

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(8080);
    address.sin_addr.s_addr = htonl(INADDR_ANY);

    if (bind(server_sc, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == -1) {
        cerr << "Bind failed" << endl;
        close(server_sc);
        return 1;
    }

    cout << "Bind successful" << endl;

    if (listen(server_sc, 5) == -1) {
        cerr << "Listen failed" << endl;
        close(server_sc);
        return 1;
    }

    cout << "Server is listening on port 8080" << endl;

    TaskManager manager;
    mutex managerMutex;

    while (true) {
        int client_sc = accept(server_sc, nullptr, nullptr);

        if (client_sc == -1) {
            cerr << "Accept failed" << endl;
            close(server_sc);
            return 1;
        }

        cout << "Client connected" << endl;

        thread clientThread(handleClient, client_sc, ref(manager), ref(managerMutex), protectedMode, cref(allowedTokens));
        clientThread.detach();
    }

    close(server_sc);
    return 0;
}
