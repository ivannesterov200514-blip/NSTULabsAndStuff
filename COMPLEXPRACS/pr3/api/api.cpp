#include "api.h"
#include <nlohmann/json.hpp>
#include <random>
#include <sstream>
#include <iomanip>
#include <cstdint>

using json = nlohmann::json;

string genReqID() {
    thread_local mt19937_64 gen(random_device{}());
    uint64_t number = gen();

    stringstream ss;
    ss << hex << setw(16) << setfill('0') << number;
    return ss.str();
}

bool isValidReqID(const string& reqID) {
    if (reqID.length() > 64 || reqID.length() < 1) return false;
    for (char c : reqID) {
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_'))
            return false;
    }
    return true;
}

// Это для генерации X-Request-ID запросов
httplib::Server::HandlerResponse requestIDMiddleware(const httplib::Request& req, httplib::Response& res) {
    string reqID;
    if (req.has_header("X-Request-ID"))
        reqID = req.get_header_value("X-Request-ID");
    if (!isValidReqID(reqID))
        reqID = genReqID();

    res.set_header("X-Request-ID", reqID);

    return httplib::Server::HandlerResponse::Unhandled;
}

// общая функция для ошибок
void sendError(httplib::Response& res, int status, const string& code, const string& message) {
    string resID = res.get_header_value("X-Request-ID");
    if (resID == "") {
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

void errorHandler(const httplib::Request&, httplib::Response& res) {
    if (!res.body.empty()) {
        return;
    }

    switch (res.status) {
        case 400:
            sendError(res, 400, "bad_request", "Некорректный HTTP-запрос");
            break;
        case 401:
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