#pragma once
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>
#include "codec.h"
#include "tasks.h"

using namespace std;

enum class ErrorCode : uint16_t {
    InvalidFrame = 1,
    UnsupportedVersion = 2,
    UnknownCommand = 3,
    Unauthorized = 4,
    InvalidToken = 5,
    NotFound = 6,
    InvalidTransition = 7,
    QueueEmpty = 8,
    MessageTooLarge = 9,
    InvalidUtf8 = 10,
    InvalidArguments = 11,
    InternalError = 12
};

class RequestError : public runtime_error {
public:
    ErrorCode code;

    RequestError(ErrorCode errorCode, const string& message) : runtime_error(message), code(errorCode) {}
};

bool isValidUtf8(const string& value);
string readValidShortString(const vector<uint8_t>& payload, size_t& pos);
string readValidLongString(const vector<uint8_t>& payload, size_t& pos);
uint64_t parseTaskId(const string& value);
string statusToString(uint8_t status);
WireTask toWireTask(const Task& task);
