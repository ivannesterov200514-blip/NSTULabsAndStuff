#pragma once

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace test_support {

constexpr uint16_t Hello = 1, Auth = 2, Ping = 3, Quit = 4;
constexpr uint16_t Create = 0x101, Get = 0x102, List = 0x103, Stats = 0x108;
constexpr char serviceToken[] = "fixture-service-token";

enum class Fault { None, WrongId, WrongMagic, TrailingByte, InvalidUtf8, SlowChunks, Drop, Gate, Delay };

struct Snapshot {
    int peak = 0;
    std::map<uint16_t, int> counts;
    std::vector<std::vector<uint16_t>> sessions;
    int count(uint16_t command) const;
    size_t opened() const;
};

class FakeBackend {
public:
    explicit FakeBackend(std::optional<std::string> token = serviceToken);
    ~FakeBackend();
    FakeBackend(const FakeBackend&) = delete;
    FakeBackend& operator=(const FakeBackend&) = delete;

    int port() const { return port_; }
    void faultOnce(uint16_t command, Fault fault);
    void delayGet(std::chrono::milliseconds delay);
    bool waitUntilEntered(std::chrono::milliseconds timeout);
    void releaseGate();
    Snapshot snapshot() const;

private:
    void acceptClients();
    void serve(int fd, size_t session);

    std::optional<std::string> token_;
    int port_ = 0;
    int listener_ = -1;
    mutable std::mutex mutex_;
    std::condition_variable changed_;
    bool stopping_ = false, entered_ = false, gateOpen_ = false;
    uint16_t faultCommand_ = 0;
    Fault fault_ = Fault::None;
    std::chrono::milliseconds getDelay_{0};
    std::set<int> clients_;
    Snapshot snapshot_;
    std::thread acceptThread_;
    std::vector<std::thread> workers_;
};

}  // namespace test_support
