#include "server_config.h"
#include "server_client.h"
#include "server_log.h"
#include <iostream>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <poll.h>
#include <signal.h>
#include <errno.h>
#include <thread>
#include <mutex>
#include <atomic>
#include <vector>
#include <unordered_set>
#include <condition_variable>
#include <chrono>
#include <memory>
#include <filesystem>

using namespace std;

static volatile sig_atomic_t stopRequested = 0;

static void stopServer(int) {
    stopRequested = 1;
}

struct ClientWorker {
    thread worker;
    shared_ptr<atomic<bool>> finished;
};

int main(int argc, char* argv[]) {
    if (argc == 2 && string(argv[1]) == "--help") {
        printServerUsage();
        return 0;
    }

    ServerConfig config;
    unordered_set<string> allowedTokens;
    TaskManager manager;
    mutex managerMutex;

    try {
        config = parseServerArguments(argc, argv);
        setLogLevel(config.logLevel);
        allowedTokens = loadServerTokens(config);
        manager.loadFromFile(config.stateFile);
        manager.saveToFile(config.stateFile);
    }
    catch (const exception& e) {
        cerr << "Server configuration or state error: " << e.what() << endl;
        return 1;
    }

    struct sigaction action{};
    action.sa_handler = stopServer;
    sigemptyset(&action.sa_mask);

    if (sigaction(SIGINT, &action, nullptr) == -1 || sigaction(SIGTERM, &action, nullptr) == -1) {
        cerr << "Failed to set signal handler" << endl;
        return 1;
    }

    int server_sc = socket(AF_INET, SOCK_STREAM, 0);

    if (server_sc == -1) {
        logMessage(LogLevel::Error, "Socket creation failed");
        return 1;
    }

    int reuse = 1;

    if (setsockopt(server_sc, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) == -1) {
        logMessage(LogLevel::Error, "Failed to set socket options");
        close(server_sc);
        return 1;
    }

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(config.port);

    if (inet_pton(AF_INET, config.host.c_str(), &address.sin_addr) != 1) {
        logMessage(LogLevel::Error, "Invalid server address");
        close(server_sc);
        return 1;
    }

    if (bind(server_sc, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == -1) {
        logMessage(LogLevel::Error, "Bind failed");
        close(server_sc);
        return 1;
    }

    if (listen(server_sc, 32) == -1) {
        logMessage(LogLevel::Error, "Listen failed");
        close(server_sc);
        return 1;
    }

    logMessage(LogLevel::Info, "Server is listening on " + config.host + ":" + to_string(config.port));
    logMessage(LogLevel::Info, string("Mode: ") + (config.protectedMode ? "protected" : "open"));
    logMessage(LogLevel::Info, "State file: " + config.stateFile);

    atomic<bool> stopping{false};
    vector<ClientWorker> workers;
    unordered_set<int> activeClients;
    mutex activeMutex;
    condition_variable activeCv;
    int exitCode = 0;

    while (!stopRequested) {
        for (auto it = workers.begin(); it != workers.end();) {
            if (it->finished->load()) {
                it->worker.join();
                it = workers.erase(it);
            }
            else {
                ++it;
            }
        }

        pollfd serverPoll{};
        serverPoll.fd = server_sc;
        serverPoll.events = POLLIN;
        int ready = poll(&serverPoll, 1, 200);

        if (ready == 0) continue;
        if (ready == -1 && errno == EINTR) continue;

        if (ready == -1 || (serverPoll.revents & (POLLERR | POLLHUP | POLLNVAL))) {
            logMessage(LogLevel::Error, "Listening socket error");
            exitCode = 1;
            break;
        }

        if (!(serverPoll.revents & POLLIN) || stopRequested) continue;

        int client_sc = accept(server_sc, nullptr, nullptr);

        if (client_sc == -1) {
            if (errno == EINTR) continue;
            logMessage(LogLevel::Error, "Accept failed");
            exitCode = 1;
            break;
        }

        timeval timeout{};
        timeout.tv_sec = config.clientTimeout;

        if (setsockopt(client_sc, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) == -1 ||
            setsockopt(client_sc, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout)) == -1) {
            logMessage(LogLevel::Error, "Failed to set client timeout");
            close(client_sc);
            continue;
        }

        logMessage(LogLevel::Info, "Client connected");
        auto finished = make_shared<atomic<bool>>(false);

        {
            lock_guard<mutex> lock(activeMutex);
            activeClients.insert(client_sc);
        }

        try {
            workers.emplace_back();
            workers.back().finished = finished;
            workers.back().worker = thread([&, client_sc, finished]() {
                handleClient(client_sc, manager, managerMutex, config, allowedTokens, stopping);

                {
                    lock_guard<mutex> lock(activeMutex);
                    activeClients.erase(client_sc);
                }

                close(client_sc);
                activeCv.notify_all();
                finished->store(true);
                logMessage(LogLevel::Info, "Client connection closed");
            });
        }
        catch (const exception& e) {
            if (!workers.empty() && !workers.back().worker.joinable() && workers.back().finished == finished) workers.pop_back();
            logMessage(LogLevel::Error, "Failed to start client thread");
            {
                lock_guard<mutex> lock(activeMutex);
                activeClients.erase(client_sc);
            }
            close(client_sc);
            exitCode = 1;
            break;
        }
    }

    stopping.store(true);
    close(server_sc);
    logMessage(LogLevel::Info, "Server is shutting down");

    {
        unique_lock<mutex> lock(activeMutex);
        bool finished = activeCv.wait_for(lock, chrono::seconds(config.shutdownTimeout), [&]() {
            return activeClients.empty();
        });

        if (!finished) {
            logMessage(LogLevel::Info, "Shutdown timeout reached, interrupting active connections");

            for (int client_sc : activeClients) {
                shutdown(client_sc, SHUT_RDWR);
            }
        }
    }

    for (ClientWorker& clientWorker : workers) {
        if (clientWorker.worker.joinable()) clientWorker.worker.join();
    }

    try {
        lock_guard<mutex> lock(managerMutex);
        manager.saveToFile(config.stateFile);
        logMessage(LogLevel::Info, "Tasks saved");
    }
    catch (const exception& e) {
        logMessage(LogLevel::Error, string("Failed to save tasks: ") + e.what());
        exitCode = 1;
    }

    logMessage(LogLevel::Info, "Server stopped");
    return exitCode;
}
