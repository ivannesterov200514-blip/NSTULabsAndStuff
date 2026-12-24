#include "mapping.h"
#include <ctime>
#include <sstream>
#include <iomanip>
#include <stdexcept>

string statusToString(uint8_t status) {
    switch (status) {
        case 1: return "queued";
        case 2: return "running";
        case 3: return "completed";
        case 4: return "failed";
        case 5: return "cancelled";
        default:
            throw invalid_argument("Неизвестный статус задачи");
    }
}

bool stringToStatus(const string& status, uint8_t& result) {
    for (uint8_t i = 1; i <= 5; i++) {
        if (statusToString(i) == status) {
            result = i;
            return true;
        }
    }
    return false;
}

string formatTimestamp(uint64_t timestamp) {
    time_t seconds = static_cast<time_t>(timestamp / 1000);
    uint64_t milliseconds = timestamp % 1000;

    tm utc{};

    if (seconds < 0 || static_cast<uint64_t>(seconds) != timestamp / 1000)
        throw invalid_argument("Некорректное время");

    if (gmtime_r(&seconds, &utc) == nullptr || utc.tm_year > 8099)
        throw invalid_argument("Некорректное время");

    char buffer[32];

    if (strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%S", &utc) == 0)
        throw invalid_argument("Ошибка форматирования времени");

    stringstream ss;
    ss << buffer << "." << setw(3) << setfill('0') << milliseconds << "Z";
    return ss.str();
}

json taskToJson(const WireTask& task) {
    json data;

    data["id"] = task.id;
    data["type"] = task.type;
    data["payload"] = task.payload;
    data["priority"] = task.priority;
    data["status"] = statusToString(task.status);
    data["created_at"] = formatTimestamp(task.created_at);
    data["updated_at"] = formatTimestamp(task.updated_at);

    if (task.status == 4)
        data["error"] = task.error;
    else
        data["error"] = nullptr;

    return data;
}

json statsToJson(const vector<uint8_t>& payload) {
    size_t pos = 0;
    json data;

    data["total"] = readU64(payload, pos);
    data["queued"] = readU64(payload, pos);
    data["running"] = readU64(payload, pos);
    data["completed"] = readU64(payload, pos);
    data["failed"] = readU64(payload, pos);
    data["cancelled"] = readU64(payload, pos);

    bool hasMaxPriority = readBool(payload, pos);

    if (hasMaxPriority) {
        uint8_t priority = readU8(payload, pos);

        if (priority > 100)
            throw invalid_argument("Некорректный приоритет");

        data["max_priority"] = priority;
    } else
        data["max_priority"] = nullptr;

    if (pos != payload.size())
        throw invalid_argument("Некорректный размер ответа");
    return data;
}

json listToJson(const vector<uint8_t>& payload, uint64_t limit, uint64_t offset) {
    size_t pos = 0;
    uint32_t total = readU32(payload, pos);
    json items = json::array();

    for (uint32_t i = 0; i < total; i++) {
        WireTask task = readTask(payload, pos);
        if (i >= offset && i - offset < limit)
            items.push_back(taskToJson(task));
    }

    if (pos != payload.size())
        throw invalid_argument("Некорректный размер ответа");

    json data;
    data["items"] = items;
    data["pagination"]["limit"] = limit;
    data["pagination"]["offset"] = offset;
    data["pagination"]["total"] = total;
    data["pagination"]["has_more"] = offset < total && items.size() < total - offset;
    return data;
}