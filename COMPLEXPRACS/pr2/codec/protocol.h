#pragma once
#include <cstdint>

enum class MessageType : uint8_t {
    Request = 1,
    Response = 2,
    Error = 3
};

enum class Command : uint16_t {
    Hello = 0x0001,
    Auth = 0x0002,
    Ping = 0x0003,
    Quit = 0x0004,
    Create = 0x0101,
    Get = 0x0102,
    List = 0x0103,
    StartNext = 0x0104,
    Complete = 0x0105,
    Fail = 0x0106,
    Cancel = 0x0107,
    Stats = 0x0108
};
