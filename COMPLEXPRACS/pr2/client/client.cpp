#include <iostream>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <cerrno>
#include <cstdlib>
#include <cctype>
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

void printUsage() {
    cout << "Usage: client_app [--server <address:port>] [--token-file <path>] [--connect-timeout <seconds>] [--response-timeout <seconds>] <command> <args>" << endl;
    cout << "Server can also be set with TASKCTL_SERVER" << endl;
    cout << "Token can also be set with TASKCTL_TOKEN or TASKCTL_TOKEN_FILE" << endl;
    cout << "Commands: shell, help, ping, auth, create, get, list, start-next, complete, fail, cancel, stats, quit" << endl;
}

int parseTimeout(const string& text) {
    size_t pos = 0;
    int seconds = stoi(text, &pos);

    if (pos != text.size() || seconds < 1 || seconds > 300) {
        throw invalid_argument("Timeout must be between 1 and 300 seconds");
    }

    return seconds;
}

bool connectWithTimeout(int client_sc, const sockaddr_in& address, int seconds) {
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

            if (getsockopt(client_sc, SOL_SOCKET, SO_ERROR, &error, &errorSize) == -1 || error != 0) result = -1;
            else result = 0;
        }
        else result = -1;
    }

    if (fcntl(client_sc, F_SETFL, flags) == -1) return false;
    return result == 0;
}

vector<string> splitShellLine(const string& line) {
    vector<string> args;
    string value;
    char quote = 0;
    bool started = false;

    for (size_t i = 0; i < line.size(); i++) {
        char c = line[i];

        if (quote == 0 && (c == '"' || c == '\'')) {
            quote = c;
            started = true;
        }
        else if (quote != 0 && c == quote) {
            quote = 0;
        }
        else if (c == '\\' && i + 1 < line.size() && ((quote == '"' && (line[i + 1] == '"' || line[i + 1] == '\\')) || (quote == 0 && (line[i + 1] == '"' || line[i + 1] == '\'' || line[i + 1] == ' ')))) {
            value += line[++i];
            started = true;
        }
        else if (quote == 0 && isspace(static_cast<unsigned char>(c))) {
            if (started) {
                args.push_back(value);
                value.clear();
                started = false;
            }
        }
        else {
            value += c;
            started = true;
        }
    }

    if (quote != 0) throw invalid_argument("Unclosed quote");
    if (started) args.push_back(value);
    return args;
}

int runShell(int client_sc, uint64_t& request_id) {
    cout << "Interactive shell. Type help for commands, quit to exit." << endl;
    string line;

    while (true) {
        cout << "taskctl> " << flush;

        if (!getline(cin, line)) {
            executeCommand(client_sc, Command::Quit, {}, request_id);
            return 0;
        }

        vector<string> words;

        try {
            words = splitShellLine(line);
        }
        catch (const exception& e) {
            cerr << "Ошибка: " << e.what() << endl;
            continue;
        }

        if (words.empty()) continue;

        string commandText = words[0];

        if (commandText == "help") {
            printCommands();
            continue;
        }

        if (commandText == "exit") commandText = "quit";
        Command command;

        if (!parseCommand(commandText, command)) {
            cerr << "Unknown command" << endl;
            continue;
        }

        vector<string> args(words.begin() + 1, words.end());
        bool success = executeCommand(client_sc, command, args, request_id);

        if (command == Command::Quit) return success ? 0 : 1;
    }
}

static sockaddr_in parseServerAddress(const string& serverAddress) {
    size_t colon = serverAddress.rfind(':');
    if (colon == string::npos || colon == 0 || colon == serverAddress.size() - 1) {
        throw invalid_argument("Invalid server address");
    }
    string ip = serverAddress.substr(0, colon);
    string portText = serverAddress.substr(colon + 1);
    size_t pos = 0;
    int port = stoi(portText, &pos);
    if (pos != portText.size() || port < 1 || port > 65535) {
        throw invalid_argument("Invalid server port");
    }

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(static_cast<uint16_t>(port));
    if (inet_pton(AF_INET, ip.c_str(), &address.sin_addr) != 1) {
        throw invalid_argument("Invalid IPv4 address");
    }
    return address;
}

static int openConnection(const sockaddr_in& address, int connectTimeout, int responseTimeout) {
    int client_sc = socket(AF_INET, SOCK_STREAM, 0);
    if (client_sc == -1) {
        cerr << "Socket creation failed" << endl;
        return -1;
    }
    if (!connectWithTimeout(client_sc, address, connectTimeout)) {
        cerr << "Could not connect to server" << endl;
        close(client_sc);
        return -1;
    }

    timeval timeout{};
    timeout.tv_sec = responseTimeout;
    if (setsockopt(client_sc, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) == -1 ||
        setsockopt(client_sc, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout)) == -1) {
        cerr << "Failed to configure socket timeout" << endl;
        close(client_sc);
        return -1;
    }
    return client_sc;
}

int main(int argc, char* argv[]) {
    string serverAddress;
    string tokenFile;
    int connectTimeout = 5;
    int responseTimeout = 5;

    const char* serverEnv = getenv("TASKCTL_SERVER");
    if (serverEnv != nullptr) serverAddress = serverEnv;

    const char* tokenFileEnv = getenv("TASKCTL_TOKEN_FILE");
    if (tokenFileEnv != nullptr) tokenFile = tokenFileEnv;

    string commandText;
    vector<string> args;

    try {
        int i = 1;

        while (i < argc) {
            string option = argv[i];

            if (option == "--help") {
                printUsage();
                printCommands();
                return 0;
            }
            else if (option == "--server" || option == "--token-file" || option == "--connect-timeout" || option == "--response-timeout") {
                if (i + 1 >= argc) throw invalid_argument("Missing option value: " + option);
                string value = argv[i + 1];

                if (option == "--server") serverAddress = value;
                else if (option == "--token-file") tokenFile = value;
                else if (option == "--connect-timeout") connectTimeout = parseTimeout(value);
                else responseTimeout = parseTimeout(value);

                i += 2;
            }
            else {
                if (option[0] == '-') throw invalid_argument("Unknown option: " + option);
                commandText = option;
                args.assign(argv + i + 1, argv + argc);
                break;
            }
        }

        if (commandText.empty()) throw invalid_argument("Command is missing");

        if (commandText == "help") {
            printUsage();
            printCommands();
            return 0;
        }

        if (serverAddress.empty()) throw invalid_argument("Server address is missing");
        if (commandText == "shell" && !args.empty()) throw invalid_argument("Command: shell");

        Command command = Command::Hello;

        if (commandText != "shell" && !parseCommand(commandText, command)) {
            throw invalid_argument("Unknown command: " + commandText);
        }

        sockaddr_in address = parseServerAddress(serverAddress);
        int client_sc = openConnection(address, connectTimeout, responseTimeout);
        if (client_sc == -1) return 1;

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

        const char* tokenEnv = getenv("TASKCTL_TOKEN");
        bool hasToken = !tokenFile.empty() || (tokenEnv != nullptr && tokenEnv[0] != '\0');
        bool needsAuth = commandText == "shell" || (command != Command::Ping && command != Command::Quit && command != Command::Auth);

        if (hasToken && needsAuth) {
            vector<string> authArgs;
            if (!tokenFile.empty()) authArgs = {"--token-file", tokenFile};

            if (!executeCommand(client_sc, Command::Auth, authArgs, request_id)) {
                close(client_sc);
                return 1;
            }
        }

        int result = 0;

        if (commandText == "shell") {
            result = runShell(client_sc, request_id);
        }
        else {
            if (command == Command::Auth && args.empty() && !tokenFile.empty()) args = {"--token-file", tokenFile};
            if (!executeCommand(client_sc, command, args, request_id)) result = 1;
        }

        close(client_sc);
        return result;
    }
    catch (const exception& e) {
        cerr << "Ошибка: " << e.what() << endl;
        printUsage();
        return 1;
    }
}
