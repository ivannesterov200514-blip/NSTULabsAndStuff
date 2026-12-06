#include "server_utils.h"
#include <sstream>
#include <iomanip>
#include <ctime>

using namespace std;

bool isValidUtf8(const string& value) {
    for (size_t i = 0; i < value.size();) {
        uint8_t first = static_cast<uint8_t>(value[i]);

        if (first < 0x80) {
            i++;
            continue;
        }

        size_t length;
        uint32_t codePoint;
        uint32_t minimum;

        if ((first & 0xE0) == 0xC0) {
            length = 2;
            codePoint = first & 0x1F;
            minimum = 0x80;
        }
        else if ((first & 0xF0) == 0xE0) {
            length = 3;
            codePoint = first & 0x0F;
            minimum = 0x800;
        }
        else if ((first & 0xF8) == 0xF0) {
            length = 4;
            codePoint = first & 0x07;
            minimum = 0x10000;
        }
        else {
            return false;
        }

        if (length > value.size() - i) return false;

        for (size_t j = 1; j < length; j++) {
            uint8_t next = static_cast<uint8_t>(value[i + j]);

            if ((next & 0xC0) != 0x80) return false;
            codePoint = (codePoint << 6) | (next & 0x3F);
        }

        if (codePoint < minimum || codePoint > 0x10FFFF) return false;
        if (codePoint >= 0xD800 && codePoint <= 0xDFFF) return false;

        i += length;
    }

    return true;
}

string readValidShortString(const vector<uint8_t>& payload, size_t& pos) {
    string value = readShortString(payload, pos);

    if (!isValidUtf8(value)) {
        throw RequestError(ErrorCode::InvalidUtf8, "Invalid UTF-8 string");
    }

    return value;
}

string readValidLongString(const vector<uint8_t>& payload, size_t& pos) {
    string value = readLongString(payload, pos);

    if (!isValidUtf8(value)) {
        throw RequestError(ErrorCode::InvalidUtf8, "Invalid UTF-8 string");
    }

    return value;
}

static uint64_t parseTimestamp(const string& date) {
    tm timeInfo{};
    timeInfo.tm_isdst = -1;
    istringstream stream(date);
    stream >> get_time(&timeInfo, "%Y-%m-%d %H:%M:%S");

    if (stream.fail()) {
        throw invalid_argument("Invalid date format");
    }

    time_t timestamp = mktime(&timeInfo);

    if (timestamp == static_cast<time_t>(-1)) {
        throw invalid_argument("Invalid timestamp");
    }

    return static_cast<uint64_t>(timestamp) * 1000;
}

uint64_t parseTaskId(const string& value) {
    if (value.empty()) {
        throw invalid_argument("Invalid task ID");
    }

    for (char c : value) {
        if (c < '0' || c > '9') {
            throw invalid_argument("Invalid task ID");
        }
    }

    return stoull(value);
}

string statusToString(uint8_t status) {
    switch (status) {
        case 1: return "queued";
        case 2: return "running";
        case 3: return "completed";
        case 4: return "failed";
        case 5: return "cancelled";
        default: throw invalid_argument("Invalid task status");
    }
}

WireTask toWireTask(const Task& task) {
    WireTask wireTask{};
    wireTask.id = to_string(task.id);
    wireTask.type = task.type;
    wireTask.payload = task.payload;
    wireTask.priority = static_cast<uint8_t>(task.priority);
    wireTask.error = task.error;

    if (task.status == "queued") {
        wireTask.status = 1;
    }
    else if (task.status == "running") {
        wireTask.status = 2;
    }
    else if (task.status == "completed") {
        wireTask.status = 3;
    }
    else if (task.status == "failed") {
        wireTask.status = 4;
    }
    else if (task.status == "cancelled") {
        wireTask.status = 5;
    }
    else {
        throw invalid_argument("Unknown task status");
    }

    wireTask.created_at = parseTimestamp(task.created_at);
    wireTask.updated_at = parseTimestamp(task.updated_at);

    return wireTask;
}
