#pragma once
#include <string>
#include <cstddef>
#include "../pool/pool.h"

using namespace std;

struct AppConfig {
    string listenAddress = "0.0.0.0";
    int listenPort = 8081;
    string tokenFile = "http_tokens.txt";
    size_t maxRequestBody = 1024 * 1024;
    int shutdownTimeout = 5;
    string logLevel = "info";

    PoolConfig pool;
};

AppConfig loadConfig(int argc, char* argv[]);