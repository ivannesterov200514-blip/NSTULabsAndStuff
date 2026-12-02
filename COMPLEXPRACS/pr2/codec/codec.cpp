#include "codec.h"
#include <stdexcept>
#include <limits>

void writeU8(vector<uint8_t>& buffer, uint8_t value) {
    buffer.push_back(value);
}

void writeU16(vector<uint8_t>& buffer, uint16_t value) {
    buffer.push_back(static_cast<uint8_t>(value >> 8));
    buffer.push_back(static_cast<uint8_t>(value & 0xFF));
}

void writeU32(vector<uint8_t>& buffer, uint32_t value) {
    buffer.push_back(static_cast<uint8_t>(value >> 24));
    buffer.push_back(static_cast<uint8_t>(value >> 16));
    buffer.push_back(static_cast<uint8_t>(value >> 8));
    buffer.push_back(static_cast<uint8_t>(value & 0xFF));
}

void writeU64(vector<uint8_t>& buffer, uint64_t value) {
    buffer.push_back(static_cast<uint8_t>(value >> 56));
    buffer.push_back(static_cast<uint8_t>(value >> 48));
    buffer.push_back(static_cast<uint8_t>(value >> 40));
    buffer.push_back(static_cast<uint8_t>(value >> 32));
    buffer.push_back(static_cast<uint8_t>(value >> 24));
    buffer.push_back(static_cast<uint8_t>(value >> 16));
    buffer.push_back(static_cast<uint8_t>(value >> 8));
    buffer.push_back(static_cast<uint8_t>(value & 0xFF));
}

uint8_t readU8(const vector<uint8_t>& buffer, size_t& pos) {
    if (pos >= buffer.size()) {
        throw out_of_range("Недостаточно байтов");
    }
    
    uint8_t result = buffer[pos];
    pos += 1;
    return result;
}

uint16_t readU16(const vector<uint8_t>& buffer, size_t& pos) {
    if (pos > buffer.size() || buffer.size() - pos < 2) {
        throw out_of_range("Недостаточно байтов");
    }

    uint16_t result = 0;
    for (size_t i = pos; i <= pos + 1; i++) {
        result <<= 8;
        result |= buffer[i];
    }
    pos += 2;
    return result;
}

uint32_t readU32(const vector<uint8_t>& buffer, size_t& pos) {
    if (pos > buffer.size() || buffer.size() - pos < 4) {
        throw out_of_range("Недостаточно байтов");
    }

    uint32_t result = 0;
    for (size_t i = pos; i <= pos + 3; i++) {
        result <<= 8;
        result |= buffer[i];
    }
    pos += 4;
    return result;
}

uint64_t readU64(const vector<uint8_t>& buffer, size_t& pos) {
    if (pos > buffer.size() || buffer.size() - pos < 8) {
        throw out_of_range("Недостаточно байтов");
    }

    uint64_t result = 0;
    for (size_t i = pos; i <= pos + 7; i++) {
        result <<= 8;
        result |= buffer[i];
    }
    pos += 8;
    return result;
}

void writeBool(vector<uint8_t>& buffer, bool value) {
    writeU8(buffer, value);
}

bool readBool(const vector<uint8_t>& buffer, size_t& pos) {
    uint8_t value = readU8(buffer, pos);

    if (value > 1) {
        throw invalid_argument("Неверное значение bool");
    }

    return value == 1;
}

void writeShortString(vector<uint8_t>& buffer, const string& value) {
    if (value.size() > numeric_limits<uint16_t>::max()) {
        throw out_of_range("Слишком длинная строка");
    }

    writeU16(buffer, static_cast<uint16_t>(value.size()));

    for (size_t i = 0; i < value.size(); i++) {
        buffer.push_back(static_cast<uint8_t>(value[i]));
    }
}

string readShortString(const vector<uint8_t>& buffer, size_t& pos) {
    uint16_t length = readU16(buffer, pos);
    
    if (pos > buffer.size() || length > buffer.size() - pos) {
        throw out_of_range("Недостаточно байтов для строки");
    }

    string result;
    for (size_t i = 0; i < length; i++) {
        result.push_back(static_cast<char>(buffer[pos]));
        pos++;
    }

    return result;
}

void writeLongString(vector<uint8_t>& buffer, const string& value) {
    if (value.size() > numeric_limits<uint32_t>::max()) {
        throw out_of_range("Слишком длинная строка");
    }

    writeU32(buffer, static_cast<uint32_t>(value.size()));

    for (size_t i = 0; i < value.size(); i++) {
        buffer.push_back(static_cast<uint8_t>(value[i]));
    }
}

string readLongString(const vector<uint8_t>& buffer, size_t& pos) {
    uint32_t length = readU32(buffer, pos);
    
    if (pos > buffer.size() || length > buffer.size() - pos) {
        throw out_of_range("Недостаточно байтов для строки");
    }

    string result;
    for (size_t i = 0; i < length; i++) {
        result.push_back(static_cast<char>(buffer[pos]));
        pos++;
    }

    return result;
}

vector<uint8_t> encodeHeader(const FrameHeader& header) {
    vector<uint8_t> buffer;

    buffer.push_back('T');
    buffer.push_back('S');
    buffer.push_back('K');
    buffer.push_back('1');
    buffer.push_back(header.version);
    buffer.push_back(header.message_type);
    writeU16(buffer, header.command);
    writeU64(buffer, header.request_id);
    writeU32(buffer, header.payload_length);

    return buffer;
}


FrameHeader decodeHeader(const vector<uint8_t>& buffer) {
    if (buffer.size() < 20) {
        throw out_of_range("Недостаточно байтов");
    }

    if (buffer[0] != 'T' || buffer[1] != 'S' || buffer[2] != 'K' || buffer[3] != '1') {
        throw invalid_argument("Это не TSK1");
    }

    FrameHeader result{};
    size_t pos = 4;
    result.version = buffer[pos];
    result.message_type = buffer[pos + 1];
    pos += 2;

    if (result.version != 1) {
        throw invalid_argument("Неподдерживаемая версия протокола");
    }
    if (result.message_type < 1 || result.message_type > 3) {
        throw invalid_argument("Неизвестный тип сообщения");
    }

    result.command = readU16(buffer, pos);
    result.request_id = readU64(buffer, pos);
    result.payload_length = readU32(buffer, pos);

    return result;
}


vector<uint8_t> encodeFrame(const Frame& frame) {
    if (frame.payload.size() > numeric_limits<uint32_t>::max()) {
        throw out_of_range("Слишком большой payload");
    }

    vector<uint8_t> result;
    FrameHeader head = frame.header;
    head.payload_length = static_cast<uint32_t>(frame.payload.size());
    result = encodeHeader(head);
    for (uint8_t i : frame.payload) {
        result.push_back(i);
    }

    return result;
}

Frame decodeFrame(const vector<uint8_t>& buffer) {
    FrameHeader header = decodeHeader(buffer);
    
    if (header.payload_length != buffer.size() - 20) {
        throw invalid_argument("Некорректная длина payload");
    }

    Frame result;
    result.header = header;
    for (size_t i = 20; i < buffer.size(); i++) {
        result.payload.push_back(buffer[i]);
    }
    
    return result;
}

void writeTask(vector<uint8_t>& buffer, const WireTask& task) {
    writeShortString(buffer, task.id);
    writeShortString(buffer, task.type);
    writeLongString(buffer, task.payload);
    if (task.priority > 100) {
        throw invalid_argument("Некорректный приоритет");
    }
    writeU8(buffer, task.priority);
    writeU8(buffer, task.status);
    if (task.status < 1 || task.status > 5) {
        throw invalid_argument("Некорректный статус");
    }
    writeU64(buffer, task.created_at);
    writeU64(buffer, task.updated_at);
    writeShortString(buffer, task.error);
}

WireTask readTask(const vector<uint8_t>& buffer, size_t& pos) {
    WireTask result;

    result.id = readShortString(buffer, pos);
    result.type = readShortString(buffer, pos);
    result.payload = readLongString(buffer, pos);
    result.priority = readU8(buffer, pos);
    if (result.priority > 100) {
        throw invalid_argument("Некорректный приоритет");
    }
    result.status = readU8(buffer, pos);
    if (result.status < 1 || result.status > 5) {
        throw invalid_argument("Некорректный статус");
    }
    result.created_at = readU64(buffer, pos);
    result.updated_at = readU64(buffer, pos);
    result.error = readShortString(buffer, pos);

    return result;
}