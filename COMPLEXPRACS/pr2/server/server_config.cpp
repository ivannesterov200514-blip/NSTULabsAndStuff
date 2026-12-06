#include "server_config.h"
#include "server_utils.h"
#include <arpa/inet.h>
#include <iostream>
#include <fstream>
#include <stdexcept>
#include <filesystem>

using namespace std;

static uint64_t parseNumber(const string& text, uint64_t minValue, uint64_t maxValue) {
    if (text.empty()) throw invalid_argument("Expected a number");

    for (char c : text) {
        if (c < '0' || c > '9') throw invalid_argument("Invalid number: " + text);
    }

    size_t pos = 0;
    uint64_t value;

    try {
        value = stoull(text, &pos);
    }
    catch (const exception&) {
        throw invalid_argument("Value out of range: " + text);
    }

    if (pos != text.size() || value < minValue || value > maxValue) {
        throw invalid_argument("Value out of range: " + text);
    }

    return value;
}

void printServerUsage() {
    cout << "Usage: ./server_app [--host <IPv4>] [--port <1-65535>] [--open | --protected <tokens.txt>]" << endl;
    cout << "                    [--max-payload <bytes>] [--client-timeout <seconds>] [--shutdown-timeout <seconds>]" << endl;
    cout << "                    [--state-file <tasks.dat|tasks.txt|tasks.json>] [--log-level <error|info|debug>]" << endl;
    cout << "Defaults: --host 0.0.0.0 --port 8080 --open --max-payload 1048576 --client-timeout 60" << endl;
    cout << "          --shutdown-timeout 10 --state-file tasks.dat --log-level info" << endl;
}

ServerConfig parseServerArguments(int argc, char* argv[]) {
    ServerConfig config;
    bool modeSpecified = false;

    for (int i = 1; i < argc; i++) {
        string option = argv[i];

        if (option == "--open") {
            if (modeSpecified) throw invalid_argument("Server mode specified more than once");
            modeSpecified = true;
            config.protectedMode = false;
        }
        else if (option == "--protected") {
            if (modeSpecified) throw invalid_argument("Server mode specified more than once");
            if (i + 1 >= argc || string(argv[i + 1]).rfind("--", 0) == 0) throw invalid_argument("Missing token file after --protected");
            modeSpecified = true;
            config.protectedMode = true;
            config.tokenFile = argv[++i];
        }
        else if (option == "--host") {
            if (i + 1 >= argc) throw invalid_argument("Missing value after --host");
            config.host = argv[++i];
        }
        else if (option == "--port") {
            if (i + 1 >= argc) throw invalid_argument("Missing value after --port");
            config.port = static_cast<uint16_t>(parseNumber(argv[++i], 1, 65535));
        }
        else if (option == "--max-payload") {
            if (i + 1 >= argc) throw invalid_argument("Missing value after --max-payload");
            config.maxPayload = static_cast<uint32_t>(parseNumber(argv[++i], 1, 16 * 1024 * 1024));
        }
        else if (option == "--client-timeout") {
            if (i + 1 >= argc) throw invalid_argument("Missing value after --client-timeout");
            config.clientTimeout = static_cast<int>(parseNumber(argv[++i], 1, 3600));
        }
        else if (option == "--state-file") {
            if (i + 1 >= argc) throw invalid_argument("Missing value after --state-file");
            config.stateFile = argv[++i];
        }
        else if (option == "--shutdown-timeout") {
            if (i + 1 >= argc) throw invalid_argument("Missing value after --shutdown-timeout");
            config.shutdownTimeout = static_cast<int>(parseNumber(argv[++i], 1, 3600));
        }
        else if (option == "--log-level") {
            if (i + 1 >= argc) throw invalid_argument("Missing value after --log-level");
            string level = argv[++i];

            if (level == "error") config.logLevel = LogLevel::Error;
            else if (level == "info") config.logLevel = LogLevel::Info;
            else if (level == "debug") config.logLevel = LogLevel::Debug;
            else throw invalid_argument("Invalid log level");
        }
        else {
            throw invalid_argument("Unknown server option: " + option);
        }
    }

    sockaddr_in check{};
    if (inet_pton(AF_INET, config.host.c_str(), &check.sin_addr) != 1) {
        throw invalid_argument("Invalid IPv4 address: " + config.host);
    }

    if (config.protectedMode && (config.tokenFile.empty() || config.tokenFile[0] == '-')) {
        throw invalid_argument("Invalid token file path");
    }

    if (config.stateFile.empty() || config.stateFile[0] == '-') {
        throw invalid_argument("Invalid state file path");
    }

    filesystem::path statePath(config.stateFile);
    string ext = statePath.extension().string();

    if (ext != ".dat" && ext != ".txt" && ext != ".json") {
        throw invalid_argument("State file must have .dat, .txt or .json extension");
    }

    filesystem::path directory = statePath.parent_path();
    if (directory.empty()) directory = ".";

    if (!filesystem::is_directory(directory) || filesystem::is_directory(statePath)) {
        throw invalid_argument("Invalid state file directory or path");
    }

    return config;
}

unordered_set<string> loadServerTokens(const ServerConfig& config) {
    unordered_set<string> allowedTokens;

    if (!config.protectedMode) return allowedTokens;

    ifstream tokenFile(config.tokenFile);

    if (!tokenFile.is_open()) {
        throw runtime_error("Failed to open token file: " + config.tokenFile);
    }

    string token;

    while (getline(tokenFile, token)) {
        if (!token.empty() && token.back() == '\r') token.pop_back();
        if (token.empty() || token[0] == '#') continue;

        if (token.size() > 65535 || !isValidUtf8(token)) {
            throw invalid_argument("Invalid token file");
        }

        allowedTokens.insert(token);
    }

    if (!tokenFile.eof() && tokenFile.fail()) {
        throw runtime_error("Failed to read token file");
    }

    if (allowedTokens.empty()) {
        throw invalid_argument("Token file is empty");
    }

    return allowedTokens;
}
