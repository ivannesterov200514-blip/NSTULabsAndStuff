#pragma once

#include <chrono>
#include <optional>
#include <string>
#include <vector>
#include <sys/types.h>

namespace test_support {

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
void waitBriefly();

template<class Predicate>
bool eventually(Predicate predicate, std::chrono::milliseconds timeout = 8s) {
    auto deadline = Clock::now() + timeout;
    do {
        if (predicate())
            return true;
        waitBriefly();
    } while (Clock::now() < deadline);
    return false;
}

class TempDir {
public:
    TempDir();
    ~TempDir();
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;
    std::string file(const std::string& name) const;

private:
    std::string path_;
};

class Process {
public:
    Process(std::vector<std::string> arguments, std::string log, bool setBackendToken = false, std::optional<std::string> token = std::nullopt);
    ~Process();
    Process(const Process&) = delete;
    Process& operator=(const Process&) = delete;
    void terminate();
    std::optional<int> waitFor(std::chrono::milliseconds timeout);
    bool running();
    std::string log() const;

private:
    bool pollExit();
    pid_t pid_ = -1;
    std::optional<int> exitCode_;
    std::string logPath_;
};

int listenLoopback(int& port);
int freePort();
bool canConnect(int port);
void writeFile(const std::string& path, const std::string& contents);

}  // namespace test_support
