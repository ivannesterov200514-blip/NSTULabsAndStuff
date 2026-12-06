#pragma once
#include <string>

using namespace std;

enum class LogLevel {
    Error = 0,
    Info = 1,
    Debug = 2
};

void setLogLevel(LogLevel level);
void logMessage(LogLevel level, const string& message);
