#pragma once
#include "../backend/backend.h"
#include <vector>
#include <mutex>
#include <condition_variable>
#include <chrono>
#include <cstddef>
#include <string>
#include <thread>
#include <atomic>

using namespace std;

struct PoolConfig {
    string serverIpAddress = "127.0.0.1:8080";
    string token;
    int connectTimeout = 5;
    int readTimeout = 5;
    int writeTimeout = 5;
    size_t minConnections = 2;
    size_t maxConnections = 8;
    size_t maxWaiters = 32;
    int acquireTimeout = 1000;
    int idleTimeout = 30;
    int healthInterval = 10;
};

class ConnectionPool {
private:
    struct IdleConnection {
        int fd;
        chrono::steady_clock::time_point idleSince;
        chrono::steady_clock::time_point lastChecked;
    };

    // Конфиг и соединения
    PoolConfig config;
    vector<IdleConnection> available;
    vector<int> busyConnections;
    size_t totalConnections = 0;
    size_t waitingRequests = 0;

    mutex mtx;
    condition_variable cv;
    bool stopping = false;
    atomic<bool> cancelOpening{false};

    // Фоновый поток для проверки соединений
    thread worker;

    void maintenanceLoop();
    void checkIdleConnections();
    void checkConnectionsHealth();
    void restoreConnections();
    bool removeBusyConnection(int fd);
    BackendResult openConnection(int& fd, BackendDeadline deadline = BackendDeadline::max());

public:
    ConnectionPool(const PoolConfig& config);
    BackendResult acquire(int& fd);
    void release(int fd, bool healthy);
    void shutdown(int timeout = 5);
    size_t readyCount();
    bool isReady();
    BackendResult execute(const Frame& request, Frame& response);
    ~ConnectionPool();
};