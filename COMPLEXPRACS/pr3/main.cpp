#include "api/api.h"
#include "auth/auth.h"
#include <iostream>
#include <exception>

int main() {
    try {
        const auto tokens = loadTokens("http_tokens.txt");
        httplib::Server server;

        server.set_pre_routing_handler([&tokens](const httplib::Request& req, httplib::Response& res) {
            requestIDMiddleware(req, res);
            return authMiddleware(req, res, tokens);
        });

        server.set_error_handler(errorHandler);
        server.Get("/health/live", healthLive);

        if (!server.listen("0.0.0.0", 8081)) {
            cerr << "Не удалось запустить HTTP-сервер\n";
            return 1;
        }

    } catch (const exception& e) {
        cerr << e.what() << '\n';
        return 1;
    }
    return 0;
}