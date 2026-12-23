#include "auth.h"
#include <fstream>
#include <stdexcept>

unordered_set<string> loadTokens(const std::string& filename) {
    ifstream file(filename);

    if (!file.is_open()) throw runtime_error("Не удалось открыть файл токенов");

    unordered_set<string> tokens;
    string line;

    while (getline(file, line)) {
        size_t start = line.find_first_not_of(" \t\r\n");

        if (start == string::npos)
            continue;

        size_t end = line.find_last_not_of(" \t\r\n");
        line = line.substr(start, end - start + 1);

        if (line[0] == '#')
            continue;
        tokens.insert(line);
    }

    if (file.bad())
        throw runtime_error("Ошибка чтения файла токенов");
    if (tokens.empty())
        throw runtime_error("Файл не содержит токенов");
    return tokens;
}

bool isAuthorized(const httplib::Request& req, const std::unordered_set<std::string>& tokens) {
    if (!req.has_header("Authorization")) return false;

    string auth = req.get_header_value("Authorization");

    if (auth == "") return false;
    if (auth.size() <= 7) return false;
    if (auth.substr(0, 7) != "Bearer ") return false;

    string token = auth.substr(7);
    return tokens.find(token) != tokens.end();
}

httplib::Server::HandlerResponse authMiddleware(const httplib::Request& req, httplib::Response& res, const unordered_set<string>& tokens) {
    if (req.path == "/api/v1" || req.path.substr(0, 8) == "/api/v1/") {
        if (!isAuthorized(req, tokens)) {
            res.set_header("WWW-Authenticate", "Bearer");
            sendError(res, 401, "unauthorized", "Необходима авторизация");
            return httplib::Server::HandlerResponse::Handled;
        }
    }

    return httplib::Server::HandlerResponse::Unhandled;
}