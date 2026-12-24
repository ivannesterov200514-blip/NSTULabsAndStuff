#include "logg.h"
#include <iostream>
#include <chrono>
#include <mutex>
#include <nlohmann/json.hpp>

static mutex logMutex;

static thread_local chrono::steady_clock::time_point requestStart;
static thread_local long long poolWaitMs = -1;
static thread_local int connectionID = -1;
static thread_local string backendResult = "not_used";

void startRequestLog() {
    requestStart = chrono::steady_clock::now();
    poolWaitMs = -1;
    connectionID = -1;
    backendResult = "not_used";
}

// информацию о работе с TCP-сервером
void recordBackendLog(BackendResult result, int fd, long long waitMs) {
    poolWaitMs = waitMs;
    connectionID = fd;

    switch (result) {
        case BackendResult::Ok:
            backendResult = "ok";
            break;
        case BackendResult::Unavailable:
            backendResult = "unavailable";
            break;
        case BackendResult::Timeout:
            backendResult = "timeout";
            break;
        case BackendResult::ProtocolError:
            backendResult = "protocol_error";
            break;
        case BackendResult::PoolExhausted:
            backendResult = "pool_exhausted";
            break;
    }
}

// замена id на { id } по тз
static string normalizeRoute(const string& path) {
    if (path == "/health/live" || path == "/health/ready" || path == "/api/v1/stats" || path == "/api/v1/tasks" || path == "/api/v1/tasks/claim")
        return path;

    string prefix = "/api/v1/tasks/";
    if (path.rfind(prefix, 0) != 0)
        return "unknown";
    string rest = path.substr(prefix.size());

    if (rest.empty())
        return "unknown";

    size_t slash = rest.find('/');
    if (slash == string::npos)
        return prefix + "{id}";

    if (slash == 0)
        return "unknown";

    string action = rest.substr(slash + 1);

    if (action == "complete" || action == "fail" || action == "cancel")
        return prefix + "{id}/" + action;

    return "unknown";
}

// получение кода ошибки из ответа
static string getErrorCode(const httplib::Response& res) {
    if (res.status < 400)
        return "-";
    // false отключает исключение при разборе некорректного JSON
    auto data = nlohmann::json::parse(res.body, nullptr, false);

    if (data.contains("error") && data["error"].is_object() && data["error"].contains("code") && data["error"]["code"].is_string())
        return data["error"]["code"].get<string>();

    return "-";
}

// вывод инфы о запросе в консоль
void logRequest(const httplib::Request& req, const httplib::Response& res, const string& level) {
    auto now = chrono::steady_clock::now();
    auto duration = chrono::duration_cast<chrono::milliseconds>(now - requestStart).count();

    if (requestStart == chrono::steady_clock::time_point{})
        duration = -1;
    if (level != "error" || res.status >= 400) {
        lock_guard<mutex> lock(logMutex);

        cout << req.method
             << " " << normalizeRoute(req.path)
             << " request_id=" << res.get_header_value("X-Request-ID")
             << " status=" << res.status
             << " duration=" << duration << "ms"
             << " pool_wait=" << poolWaitMs << "ms"
             << " backend=" << backendResult
             << " connection=" << connectionID
             << " error=" << getErrorCode(res)
             << endl;
    }

    // Сбрасываем данные после обработки запроса
    requestStart = chrono::steady_clock::time_point{};
    poolWaitMs = -1;
    connectionID = -1;
    backendResult = "not_used";
}