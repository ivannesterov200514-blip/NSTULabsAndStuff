#include "api.h"
#include <nlohmann/json.hpp>
#include <random>
#include <sstream>
#include <iomanip>
#include <cstdint>
#include "../mapping/mapping.h"
#include "commands.h"
#include <functional>
#include "protocol.h"
#include <cctype>
#include <stdexcept>

using json = nlohmann::json;

string genReqID() {
    thread_local mt19937_64 gen(random_device{}());
    uint64_t number = gen();

    stringstream ss;
    ss << hex << setw(16) << setfill('0') << number;
    return ss.str();
}

bool isValidReqID(const string& reqID) {
    if (reqID.length() > 64 || reqID.length() < 1)
        return false;

    for (char c : reqID) {
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_'))
            return false;
    }
    return true;
}

httplib::Server::HandlerResponse requestIDMiddleware(const httplib::Request& req, httplib::Response& res) {
    string reqID;
    if (req.has_header("X-Request-ID"))
        reqID = req.get_header_value("X-Request-ID");
    if (!isValidReqID(reqID))
        reqID = genReqID();

    res.set_header("X-Request-ID", reqID);

    return httplib::Server::HandlerResponse::Unhandled;
}

// Общая функция для ошибок
void sendError(httplib::Response& res, int status, const string& code, const string& message) {
    string resID = res.get_header_value("X-Request-ID");

    if (resID.empty()) {
        resID = genReqID();
        res.set_header("X-Request-ID", resID);
    }

    json errordata;
    errordata["error"]["request_id"] = resID;
    errordata["error"]["details"] = nullptr;
    errordata["error"]["code"] = code;
    errordata["error"]["message"] = message;

    res.status = status;
    string body = errordata.dump();
    res.set_content(body, "application/json; charset=utf-8");
}

void errorHandler(const httplib::Request& req, httplib::Response& res) {
    // Некоторые ошибки возникают до вызова middleware
    if (!res.has_header("X-Request-ID"))
        requestIDMiddleware(req, res);

    if (res.status < 400 || !res.body.empty())
        return;

    switch (res.status) {
        case 400:
            sendError(res, 400, "bad_request", "Некорректный HTTP-запрос");
            break;

        case 401:
            if (!res.has_header("WWW-Authenticate"))
                res.set_header("WWW-Authenticate", "Bearer");

            sendError(res, 401, "unauthorized", "Необходима авторизация");
            break;

        case 404:
            sendError(res, 404, "route_not_found", "Маршрут не найден");
            break;

        case 405:
            sendError(res, 405, "method_not_allowed", "Метод не поддерживается");
            break;

        case 409:
            sendError(res, 409, "invalid_transition", "Недопустимый переход состояния задачи");
            break;

        case 413:
            sendError(res, 413, "payload_too_large", "Превышен допустимый размер тела запроса");
            break;

        case 415:
            sendError(res, 415, "unsupported_media_type", "Неподдерживаемый тип содержимого");
            break;

        case 422:
            sendError(res, 422, "validation_failed", "Ошибка валидации входных данных");
            break;

        case 500:
            sendError(res, 500, "internal_error", "Внутренняя ошибка сервера");
            break;

        case 502:
            sendError(res, 502, "backend_protocol_error", "Ошибка протокола TCP-сервера");
            break;

        case 503:
            sendError(res, 503, "backend_unavailable", "TCP-сервер недоступен");
            break;

        case 504:
            sendError(res, 504, "backend_timeout", "Превышено время ожидания ответа TCP-сервера");
            break;

        default:
            sendError(res, res.status, "http_error", "Ошибка обработки HTTP-запроса");
            break;
    }
}

void healthLive(const httplib::Request&, httplib::Response& res) {
    json data;
    data["status"] = "ok";
    res.status = 200;

    string body = data.dump();
    res.set_content(body, "application/json; charset=utf-8");
}

void healthReady(const httplib::Request&, httplib::Response& res, ConnectionPool& pool) {
    json data;

    if (pool.isReady()) {
        data["status"] = "ready";
        res.status = 200;
    } else {
        data["status"] = "not_ready";
        res.status = 503;
    }
    res.set_content(data.dump(), "application/json; charset=utf-8");
}

// Ошибки подключения, тайм-аутов и пула
void sendBackendError(httplib::Response& res, BackendResult result) {
    switch (result) {
        case BackendResult::Ok:
            break;
        case BackendResult::Unavailable:
            sendError(res, 503, "backend_unavailable", "TCP-сервер недоступен");
            break;
        case BackendResult::Timeout:
            sendError(res, 504, "backend_timeout", "Превышено время ожидания ответа TCP-сервера");
            break;
        case BackendResult::ProtocolError:
            sendError(res, 502, "backend_protocol_error", "Ошибка протокола TCP-сервера");
            break;
        case BackendResult::PoolExhausted:
            res.set_header("Retry-After", "1");
            sendError(res, 503, "backend_pool_exhausted", "Нет свободных соединений");
            break;
    }
}

// ошибки из бин протокола
void sendBackendResponseError(httplib::Response& res, const Frame& response) {
    size_t pos = 0;

    uint16_t code = readU16(response.payload, pos);

    switch (code) {
        case 4:
        case 5:
            sendBackendError(res, BackendResult::Unavailable);
            break;

        case 6:
            sendError(res, 404, "task_not_found", "Задача не найдена");
            break;

        case 7:
            sendError(res, 409, "invalid_transition", "Недопустимый переход состояния задачи");
            break;

        case 8:
            if (response.header.command == static_cast<uint16_t>(Command::StartNext)) {
                res.status = 204;
                res.body.clear();

            } else {
                sendBackendError(res, BackendResult::ProtocolError);
            }

            break;

        case 9:
            sendError(res, 413, "payload_too_large", "Превышен допустимый размер данных");
            break;

        case 10:
        case 11:
            sendError(res, 422, "validation_failed", "Некорректные данные задачи");
            break;

        case 12:
            sendError(res, 500, "internal_error", "Внутренняя ошибка сервера");
            break;

        default:
            sendBackendError(res, BackendResult::ProtocolError);
            break;
    }
}

uint64_t getBackendRequestID(const httplib::Response& res) {
    string reqID = res.get_header_value("X-Request-ID");
    return static_cast<uint64_t>(hash<string>{}(reqID));
}

void getStats(const httplib::Request&, httplib::Response& res, ConnectionPool& pool) {
    Frame request = makeStatsRequest(getBackendRequestID(res));
    Frame response;

    BackendResult result = pool.execute(request, response);

    if (result != BackendResult::Ok) {
        sendBackendError(res, result);
        return;
    }

    if (response.header.message_type == static_cast<uint8_t>(MessageType::Error)) {
        sendBackendResponseError(res, response);
        return;
    }

    try {
        json data = statsToJson(response.payload);

        res.status = 200;
        res.set_content(data.dump(), "application/json; charset=utf-8");
    } catch (const bad_alloc&) {
        throw;
    } catch (const exception&) {
        sendBackendError(res, BackendResult::ProtocolError);
    }
}

// Удаление пробелов в начале и конце строки
static string trim(const string& text) {
    size_t start = text.find_first_not_of(" \t");

    if (start == string::npos)
        return "";

    size_t end = text.find_last_not_of(" \t");

    return text.substr(start, end - start + 1);
}

bool isJsonContent(const httplib::Request& req) {
    string contentType = req.get_header_value("Content-Type");

    for (char& c : contentType) {
        c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    }

    size_t semicolon = contentType.find(';');

    string mediaType = trim(contentType.substr(0, semicolon));

    if (mediaType != "application/json")
        return false;

    if (semicolon == string::npos)
        return true;

    string parameter = trim(contentType.substr(semicolon + 1));

    size_t equal = parameter.find('=');

    if (equal == string::npos)
        return false;

    string parameterName = trim(parameter.substr(0, equal));
    string parameterValue = trim(parameter.substr(equal + 1));

    return parameterName == "charset" && (parameterValue == "utf-8" || parameterValue == "\"utf-8\"");
}

size_t utf8Length(const string& text) {
    size_t count = 0;

    for (unsigned char c : text) {
        if ((c & 0xC0) != 0x80)
            count++;
    }

    return count;
}

bool isValidCreateData(const json& data) {
    if (!data.is_object() || data.size() != 3)
        return false;

    if (!data.contains("type") || !data.contains("payload") || !data.contains("priority"))
        return false;

    if (!data["type"].is_string() || !data["payload"].is_string() || !data["priority"].is_number_integer())
        return false;

    string type = data["type"].get<string>();

    if (type.empty() || utf8Length(type) > 64)
        return false;

    // Отдельно проверяем беззнаковые числа, чтобы избежать переполнения
    if (data["priority"].is_number_unsigned()) {
        if (data["priority"].get<uint64_t>() > 100)
            return false;

    } else {
        int64_t priority = data["priority"].get<int64_t>();

        if (priority < 0 || priority > 100)
            return false;
    }

    return true;
}

bool isValidTaskID(const string& id) {
    if (id.empty() || id.size() > 20)
        return false;

    for (char c : id) {
        if (c < '0' || c > '9')
            return false;
    }
    try {
        stoull(id);
    } catch (const exception&) {
        return false;
    }
    return true;
}

void createTask(const httplib::Request& req, httplib::Response& res, ConnectionPool& pool) {
    if (!isJsonContent(req)) {
        sendError(res, 415, "unsupported_media_type", "Ожидается application/json");
        return;
    }

    json data = json::parse(req.body, nullptr, false);

    if (data.is_discarded()) {
        sendError(res, 400, "invalid_json", "Некорректный JSON");
        return;
    }
    if (!isValidCreateData(data)) {
        sendError(res, 422, "validation_failed", "Некорректные данные задачи");
        return;
    }

    string type = data["type"].get<string>();
    string payload = data["payload"].get<string>();
    uint8_t priority = data["priority"].get<uint8_t>();

    Frame request = makeCreateRequest(getBackendRequestID(res), type, priority, payload);
    Frame response;
    BackendResult result = pool.execute(request, response);

    if (result != BackendResult::Ok) {
        sendBackendError(res, result);
        return;
    }

    if (response.header.message_type == static_cast<uint8_t>(MessageType::Error)) {
        sendBackendResponseError(res, response);
        return;
    }

    try {
        size_t pos = 0;
        string id = readShortString(response.payload, pos);

        if (!isValidTaskID(id) || pos != response.payload.size()) {
            sendBackendError(res, BackendResult::ProtocolError);
            return;
        }

        json resultData;
        resultData["id"] = id;

        res.status = 201;
        res.set_header("Location", "/api/v1/tasks/" + id);
        res.set_content(resultData.dump(), "application/json; charset=utf-8");
    } catch (const bad_alloc&) {
        throw;
    } catch (const exception&) {
        sendBackendError(res, BackendResult::ProtocolError);
    }
}

void sendTaskResponse(httplib::Response& res, const Frame& response) {
    try {
        size_t pos = 0;
        WireTask task = readTask(response.payload, pos);

        if (pos != response.payload.size())
            throw invalid_argument("Некорректный размер ответа");

        json data = taskToJson(task);
        res.status = 200;
        res.set_content(data.dump(), "application/json; charset=utf-8");
    } catch (const bad_alloc&) {
        throw;
    } catch (const exception&) {
        sendBackendError(res, BackendResult::ProtocolError);
    }
}

void executeTaskCommand(httplib::Response& res, ConnectionPool& pool, const Frame& request) {
    Frame response;
    BackendResult result = pool.execute(request, response);

    if (result != BackendResult::Ok) {
        sendBackendError(res, result);
        return;
    }
    if (response.header.message_type == static_cast<uint8_t>(MessageType::Error)) {
        sendBackendResponseError(res, response);
        return;
    }
    sendTaskResponse(res, response);
}

void getTask(const httplib::Request& req, httplib::Response& res, ConnectionPool& pool) {
    string id = req.matches[1].str();

    if (!isValidTaskID(id)) {
        sendError(res, 422, "validation_failed", "Некорректный идентификатор задачи");
        return;
    }

    Frame request = makeGetRequest(getBackendRequestID(res), id);
    executeTaskCommand(res, pool, request);
}

// Вспомогательные функции для получения списка
bool parseUnsigned(const string& text, uint64_t& result) {
    if (text.empty())
        return false;

    for (char c : text) {
        if (c < '0' || c > '9')
            return false;
    }
    try {
        result = stoull(text);
    } catch (const out_of_range&) {
        return false;
    }
    return true;
}

bool parseListParams(const httplib::Request& req, uint64_t& limit, uint64_t& offset, bool& hasFilter, uint8_t& status) {
    limit = 50;
    offset = 0;
    hasFilter = false;
    status = 0;

    for (const auto& param : req.params) {
        if (req.params.count(param.first) > 1)
            return false;

        if (param.first == "limit") {
            if (!parseUnsigned(param.second, limit) || limit < 1 || limit > 200)
                return false;

        } else if (param.first == "offset") {
            if (!parseUnsigned(param.second, offset))
                return false;

        } else if (param.first == "status") {
            if (!stringToStatus(param.second, status))
                return false;

            hasFilter = true;
        } else {
            return false;
        }
    }
    return true;
}

void getTasks(const httplib::Request& req, httplib::Response& res, ConnectionPool& pool) {
    uint64_t limit, offset;
    bool hasFilter;
    uint8_t status;

    if (!parseListParams(req, limit, offset, hasFilter, status)) {
        sendError(res, 422, "validation_failed", "Некорректные параметры списка");
        return;
    }
    Frame request = makeListRequest(getBackendRequestID(res), hasFilter, status);
    Frame response;
    BackendResult result = pool.execute(request, response);

    if (result != BackendResult::Ok) {
        sendBackendError(res, result);
        return;
    }
    if (response.header.message_type == static_cast<uint8_t>(MessageType::Error)) {
        sendBackendResponseError(res, response);
        return;
    }

    try {
        json data = listToJson(response.payload, limit, offset);

        res.status = 200;
        res.set_content(data.dump(), "application/json; charset=utf-8");
    } catch (const bad_alloc&) {
        throw;
    } catch (const exception&) {
        sendBackendError(res, BackendResult::ProtocolError);
    }
}

void claimTask(const httplib::Request& req, httplib::Response& res, ConnectionPool& pool) {
    if (!req.body.empty()) {
        sendError(res, 422, "validation_failed", "Тело запроса должно отсутствовать");
        return;
    }
    Frame request = makeStartNextRequest(getBackendRequestID(res));
    executeTaskCommand(res, pool, request);
}

void completeTask(const httplib::Request& req, httplib::Response& res, ConnectionPool& pool) {
    string id = req.matches[1].str();

    if (!isValidTaskID(id) || !req.body.empty()) {
        sendError(res, 422, "validation_failed", "Некорректный запрос");
        return;
    }
    Frame request = makeCompleteRequest(getBackendRequestID(res), id);
    executeTaskCommand(res, pool, request);
}

void cancelTask(const httplib::Request& req, httplib::Response& res, ConnectionPool& pool) {
    string id = req.matches[1].str();

    if (!isValidTaskID(id) || !req.body.empty()) {
        sendError(res, 422, "validation_failed", "Некорректный запрос");
        return;
    }
    Frame request = makeCancelRequest(getBackendRequestID(res), id);
    executeTaskCommand(res, pool, request);
}

void failTask(const httplib::Request& req, httplib::Response& res, ConnectionPool& pool) {
    string id = req.matches[1].str();

    if (!isValidTaskID(id)) {
        sendError(res, 422, "validation_failed", "Некорректный идентификатор задачи");
        return;
    }
    if (!isJsonContent(req)) {
        sendError(res, 415, "unsupported_media_type", "Ожидается application/json");
        return;
    }

    json data = json::parse(req.body, nullptr, false);

    if (data.is_discarded()) {
        sendError(res, 400, "invalid_json", "Некорректный JSON");
        return;
    }
    if (!data.is_object() || data.size() != 1 || !data.contains("error") || !data["error"].is_string()) {
        sendError(res, 422, "validation_failed", "Некорректное поле error");
        return;
    }

    string error = data["error"].get<string>();

    if (error.empty() || utf8Length(error) > 512) {
        sendError(res, 422, "validation_failed", "Некорректная длина описания ошибки");
        return;
    }
    Frame request = makeFailRequest(getBackendRequestID(res), id, error);
    executeTaskCommand(res, pool, request);
}

static string getAllowedMethods(const string& path) {
    if (path == "/health/live" || path == "/health/ready" || path == "/api/v1/stats")
        return "GET, HEAD";

    if (path == "/api/v1/tasks")
        return "GET, HEAD, POST";

    if (path == "/api/v1/tasks/claim")
        return "POST";

    string prefix = "/api/v1/tasks/";

    if (path.rfind(prefix, 0) != 0)
        return "";

    string rest = path.substr(prefix.size());

    if (rest.empty())
        return "";

    size_t slash = rest.find('/');

    if (slash == string::npos)
        return "GET, HEAD";

    if (slash == 0)
        return "";

    string action = rest.substr(slash + 1);

    if (action == "complete" || action == "fail" || action == "cancel")
        return "POST";

    return "";
}

httplib::Server::HandlerResponse methodMiddleware(const httplib::Request& req, httplib::Response& res) {
    string allowed = getAllowedMethods(req.path);

    if (allowed.empty())
        return httplib::Server::HandlerResponse::Unhandled;

    if ((req.method == "GET" || req.method == "HEAD") && allowed.find("GET") != string::npos)
        return httplib::Server::HandlerResponse::Unhandled;

    if (req.method == "POST" && allowed.find("POST") != string::npos)
        return httplib::Server::HandlerResponse::Unhandled;

    res.set_header("Allow", allowed);
    sendError(res, 405, "method_not_allowed", "Метод не поддерживается");

    return httplib::Server::HandlerResponse::Handled;
}