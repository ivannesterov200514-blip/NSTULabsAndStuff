#include "api/api.h"
#include "auth/auth.h"
#include <iostream>
#include <exception>
#include "backend/backend.h"
#include <unistd.h>

int main() {
    try {
        const auto tokens = loadTokens("http_tokens.txt");

        int fd = -1;
        BackendResult result = openReadyConnection("127.0.0.1:8080", 5, 5, "", fd);

        if (result == BackendResult::Ok) {
            cout << "TCP-соединение успешно установлено" << endl;
            close(fd);
        } else {
            cerr << "Ошибка подключения к TCP-серверу" << endl;
        }
        PoolConfig config;
        ConnectionPool pool(config);

        httplib::Server server;

        server.set_pre_routing_handler([&tokens](const httplib::Request& req, httplib::Response& res) {
            requestIDMiddleware(req, res);
            return authMiddleware(req, res, tokens);
        });

        server.set_error_handler(errorHandler);
        server.Get("/health/live", healthLive);
        server.Get("/health/ready", [&pool](const httplib::Request& req, httplib::Response& res) {
            healthReady(req, res, pool);
        });
        server.Get("/api/v1/stats", [&pool](const httplib::Request& req, httplib::Response& res) {
            getStats(req, res, pool);
        });
        server.Post("/api/v1/tasks", [&pool](const httplib::Request& req, httplib::Response& res) {
            createTask(req, res, pool);
        });
        server.Get("/api/v1/tasks/([^/]+)", [&pool](const httplib::Request& req, httplib::Response& res) {
            getTask(req, res, pool);
        });
        server.Get("/api/v1/tasks", [&pool](const httplib::Request& req, httplib::Response& res) {
            getTasks(req, res, pool);
        });
        server.Post("/api/v1/tasks/claim", [&pool](const httplib::Request& req, httplib::Response& res) {
            claimTask(req, res, pool);
        });
        server.Post("/api/v1/tasks/([^/]+)/complete", [&pool](const httplib::Request& req, httplib::Response& res) {
            completeTask(req, res, pool);
        });
        server.Post("/api/v1/tasks/([^/]+)/cancel", [&pool](const httplib::Request& req, httplib::Response& res) {
            cancelTask(req, res, pool);
        });
        server.Post("/api/v1/tasks/([^/]+)/fail", [&pool](const httplib::Request& req, httplib::Response& res) {
            failTask(req, res, pool);
        });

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