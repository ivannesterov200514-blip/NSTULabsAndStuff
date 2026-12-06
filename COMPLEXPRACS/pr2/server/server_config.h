#pragma once
#include <cstdint>
#include <string>
#include <unordered_set>
#include "server_log.h"

using namespace std;

struct ServerConfig {
    string host = "0.0.0.0";
    uint16_t port = 8080;
    bool protectedMode = false;
    string tokenFile;
    uint32_t maxPayload = 1024 * 1024;
    int clientTimeout = 60;
    int shutdownTimeout = 10;
    string stateFile = "tasks.dat";
    LogLevel logLevel = LogLevel::Info;
};

ServerConfig parseServerArguments(int argc, char* argv[]);
unordered_set<string> loadServerTokens(const ServerConfig& config);
void printServerUsage();
