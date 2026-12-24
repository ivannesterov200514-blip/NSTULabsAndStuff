#include "config.h"
#include <arpa/inet.h>
#include <cstdlib>
#include <cstdint>
#include <stdexcept>

static uint64_t parseNumber(const string& text, uint64_t minValue, uint64_t maxValue) {
    if (text.empty())
        throw invalid_argument("Ожидается число");

    for (char c : text) {
        if (c < '0' || c > '9')
            throw invalid_argument("Некорректное число: " + text);
    }

    size_t pos = 0;
    uint64_t value;

    try {
        value = stoull(text, &pos);
    } catch (const exception&) {
        throw invalid_argument("Число вне допустимого диапазона: " + text);
    }

    if (pos != text.size() || value < minValue || value > maxValue)
        throw invalid_argument("Число вне допустимого диапазона: " + text);

    return value;
}

AppConfig loadConfig(int argc, char* argv[]) {
    AppConfig config;

    for (int i = 1; i < argc; i++) {
        string option = argv[i];

        if (i + 1 >= argc || string(argv[i + 1]).rfind("--", 0) == 0)
            throw invalid_argument("Отсутствует значение параметра " + option);

        string value = argv[++i];

        if (option == "--host")
            config.listenAddress = value;
        else if (option == "--port")
            config.listenPort = static_cast<int>(parseNumber(value, 1, 65535));
        else if (option == "--token-file")
            config.tokenFile = value;
        else if (option == "--backend")
            config.pool.serverIpAddress = value;
        else if (option == "--min-connections")
            config.pool.minConnections = parseNumber(value, 1, 1024);
        else if (option == "--max-connections")
            config.pool.maxConnections = parseNumber(value, 1, 1024);
        else if (option == "--max-waiters")
            config.pool.maxWaiters = parseNumber(value, 0, 10000);
        else if (option == "--connect-timeout")
            config.pool.connectTimeout = static_cast<int>(parseNumber(value, 1, 300));
        else if (option == "--response-timeout") {
            config.pool.readTimeout = static_cast<int>(parseNumber(value, 1, 300));
            config.pool.writeTimeout = config.pool.readTimeout;
        }
        else if (option == "--read-timeout")
            config.pool.readTimeout = static_cast<int>(parseNumber(value, 1, 300));
        else if (option == "--write-timeout")
            config.pool.writeTimeout = static_cast<int>(parseNumber(value, 1, 300));
        else if (option == "--acquire-timeout")
            config.pool.acquireTimeout = static_cast<int>(parseNumber(value, 1, 300000));
        else if (option == "--idle-timeout")
            config.pool.idleTimeout = static_cast<int>(parseNumber(value, 1, 86400));
        else if (option == "--health-interval")
            config.pool.healthInterval = static_cast<int>(parseNumber(value, 1, 86400));
        else if (option == "--shutdown-timeout")
            config.shutdownTimeout = static_cast<int>(parseNumber(value, 1, 300));
        else if (option == "--max-request-body")
            config.maxRequestBody = parseNumber(value, 1, 1024 * 1024);
        else if (option == "--log-level")
            config.logLevel = value;
        else
            throw invalid_argument("Неизвестный параметр: " + option);
    }

    const char* token = getenv("BACKEND_TOKEN");

    if (token != nullptr)
        config.pool.token = token;

    sockaddr_in check{};

    if (inet_pton(AF_INET, config.listenAddress.c_str(), &check.sin_addr) != 1)
        throw invalid_argument("Некорректный IPv4-адрес HTTP-сервера");

    if (config.pool.minConnections > config.pool.maxConnections)
        throw invalid_argument("Минимальный размер пула превышает максимальный");

    if (config.pool.serverIpAddress.empty() || config.tokenFile.empty())
        throw invalid_argument("Некорректная конфигурация сервера");

    if (config.logLevel != "debug" && config.logLevel != "info" && config.logLevel != "error")
        throw invalid_argument("Некорректный уровень журналирования");

    return config;
}