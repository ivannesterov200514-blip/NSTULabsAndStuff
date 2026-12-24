#include "api/api.h"
#include "auth/auth.h"
#include "config/config.h"
#include <iostream>
#include <exception>
#include "logs/logg.h"

int main(int argc, char* argv[]) {
    try {
        AppConfig config = loadConfig(argc, argv);
        unordered_set<string> tokens = loadTokens(config.tokenFile);
        ConnectionPool pool(config.pool);

        size_t ready = pool.readyCount();

        if (ready > 0) {
            cout << "TCP-соединения успешно установлены: " << ready << endl;
        } else {
            cerr << "Нет готовых TCP-соединений" << endl;
        }

        httplib::Server server;

        server.set_payload_max_length(config.maxRequestBody);

        server.set_pre_routing_handler([&tokens](const httplib::Request& req, httplib::Response& res) {
            startRequestLog();
            requestIDMiddleware(req, res);
            auto result = authMiddleware(req, res, tokens);
            
            if (result == httplib::Server::HandlerResponse::Handled)
                return result;
                
            return methodMiddleware(req, res);
        });
        server.set_logger([&config](const httplib::Request& req, const httplib::Response& res) {
            logRequest(req, res, config.logLevel);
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

        cout << "Запуск HTTP-сервера: " << config.listenAddress << ":" << config.listenPort << endl;

        if (!server.listen(config.listenAddress, config.listenPort)) {
            cerr << "Не удалось запустить HTTP-сервер\n";
            return 1;
        }

    } catch (const exception& e) {
        cerr << e.what() << '\n';
        return 1;
    }
    return 0;
}