#pragma once
#include <cstdint>
#include <vector>
#include <string>
#include <stdexcept>

using namespace std;

void writeU8(vector<uint8_t>& buffer, uint8_t value);
void writeU16(vector<uint8_t>& buffer, uint16_t value);
void writeU32(vector<uint8_t>& buffer, uint32_t value);
void writeU64(vector<uint8_t>& buffer, uint64_t value);

uint8_t readU8(const vector<uint8_t>& buffer, size_t& pos);
uint16_t readU16(const vector<uint8_t>& buffer, size_t& pos);
uint32_t readU32(const vector<uint8_t>& buffer, size_t& pos);
uint64_t readU64(const vector<uint8_t>& buffer, size_t& pos);

void writeBool(vector<uint8_t>& buffer, bool value);
bool readBool(const vector<uint8_t>& buffer, size_t& pos);

void writeShortString(vector<uint8_t>& buffer, const string& value);
string readShortString(const vector<uint8_t>& buffer, size_t& pos);

void writeLongString(vector<uint8_t>& buffer, const string& value);
string readLongString(const vector<uint8_t>& buffer, size_t& pos);

struct FrameHeader {
    uint8_t version;
    uint8_t message_type;
    uint16_t command;
    uint64_t request_id;
    uint32_t payload_length;
};

vector<uint8_t> encodeHeader(const FrameHeader& header);
FrameHeader decodeHeader(const vector<uint8_t>& buffer);

struct Frame {
    FrameHeader header;
    vector<uint8_t> payload;
};

vector<uint8_t> encodeFrame(const Frame& frame);
Frame decodeFrame(const vector<uint8_t>& buffer);

struct WireTask {
    string id;
    string type;
    string payload;
    uint8_t priority;
    uint8_t status;
    uint64_t created_at;
    uint64_t updated_at;
    string error;
};

void writeTask(vector<uint8_t>& buffer, const WireTask& task);
WireTask readTask(const vector<uint8_t>& buffer, size_t& pos);