#include "server_log.h"
#include <atomic>
#include <iostream>
#include <mutex>

using namespace std;

static atomic<int> currentLogLevel{static_cast<int>(LogLevel::Info)};
static mutex logMutex;

void setLogLevel(LogLevel level) {
    currentLogLevel.store(static_cast<int>(level));
}

void logMessage(LogLevel level, const string& message) {
    if (static_cast<int>(level) > currentLogLevel.load()) return;

    lock_guard<mutex> lock(logMutex);

    if (level == LogLevel::Error) cerr << "[ERROR] ";
    else if (level == LogLevel::Debug) cout << "[DEBUG] ";
    else cout << "[INFO] ";

    if (level == LogLevel::Error) cerr << message << endl;
    else cout << message << endl;
}
