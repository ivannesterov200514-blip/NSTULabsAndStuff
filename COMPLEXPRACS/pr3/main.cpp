#include "api/api.h"
#include "auth/auth.h"
#include "config/config.h"
#include <iostream>
#include <exception>
#include "logs/logg.h"

#include <signal.h>
#include <pthread.h>
#include <atomic>
#include <thread>
#include <chrono>
#include <stdexcept>

void waitForShutdown(httplib::Server& server, ConnectionPool& pool, int timeout, const sigset_t& signals, atomic<bool>& finished) {
    while (!finished.load()) {
        timespec wait{};
        wait.tv_nsec = 100000000;
        int sig = sigtimedwait(&signals, nullptr, &wait);

        if (sig == SIGINT || sig == SIGTERM) {
            while (!server.is_running() && !finished.load())
                this_thread::sleep_for(chrono::milliseconds(10));

            if (finished.load())
                return;

            cout << "Завершение работы сервера.." << endl;
            server.stop();
            pool.shutdown(timeout);
            return;
        }
    }
}

int main(int argc, char* argv[]) {
    try {
        sigset_t signals;
        sigemptyset(&signals);
        sigaddset(&signals, SIGINT);
        sigaddset(&signals, SIGTERM);

        if (pthread_sigmask(SIG_BLOCK, &signals, nullptr) != 0)
            throw runtime_error("Не удалось настроить обработку сигналов");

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
        int httpTimeout = config.shutdownTimeout;

        if (httpTimeout > 5)
            httpTimeout = 5;

        server.set_read_timeout(httpTimeout, 0);
        server.set_write_timeout(httpTimeout, 0);
        server.set_keep_alive_timeout(httpTimeout);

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
        server.set_exception_handler([](const httplib::Request& req, httplib::Response& res, exception_ptr) {
            if (!res.has_header("X-Request-ID"))
                requestIDMiddleware(req, res);

            sendError(res, 500, "internal_error", "Внутренняя ошибка сервера");
        });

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

        atomic<bool> finished = false;

        thread signalThread([&]() {
            waitForShutdown(server, pool, config.shutdownTimeout, signals, finished);
        });

        bool result;

        try {
            result = server.listen(config.listenAddress, config.listenPort);
        } catch (...) {
            finished = true;
            signalThread.join();
            throw;
        }
        finished = true;
        signalThread.join();

        if (!result) {
            cerr << "Не удалось запустить HTTP-сервер" << endl;
            return 1;
        }
        cout << "HTTP-сервер остановлен" << endl;

    } catch (const exception& e) {
        cerr << e.what() << '\n';
        return 1;
    }
    return 0;
}