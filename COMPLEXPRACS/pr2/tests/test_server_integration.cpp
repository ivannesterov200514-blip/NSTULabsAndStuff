#include <gtest/gtest.h>
#include <arpa/inet.h>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#include <fcntl.h>

using namespace std;

namespace network_test {

constexpr uint16_t Hello = 0x0001;
constexpr uint16_t Auth = 0x0002;
constexpr uint16_t Ping = 0x0003;
constexpr uint16_t Quit = 0x0004;
constexpr uint16_t Create = 0x0101;
constexpr uint16_t Get = 0x0102;
constexpr uint16_t List = 0x0103;
constexpr uint16_t StartNext = 0x0104;
constexpr uint16_t Complete = 0x0105;
constexpr uint16_t Fail = 0x0106;
constexpr uint16_t Cancel = 0x0107;
constexpr uint16_t Stats = 0x0108;

inline void put16(vector<uint8_t>& b, uint16_t x) {
    b.push_back(static_cast<uint8_t>(x >> 8));
    b.push_back(static_cast<uint8_t>(x));
}

inline void put32(vector<uint8_t>& b, uint32_t x) {
    for (int i = 3; i >= 0; i--) b.push_back(static_cast<uint8_t>(x >> (i * 8)));
}

inline void put64(vector<uint8_t>& b, uint64_t x) {
    for (int i = 7; i >= 0; i--) b.push_back(static_cast<uint8_t>(x >> (i * 8)));
}

inline uint64_t takeNumber(const vector<uint8_t>& b, size_t& pos, size_t count) {
    if (pos > b.size() || count > b.size() - pos) throw runtime_error("Short response");
    uint64_t x = 0;
    for (size_t i = 0; i < count; i++) x = (x << 8) | b[pos++];
    return x;
}

inline vector<uint8_t> shortString(const string& s) {
    if (s.size() > 65535) throw runtime_error("String is too long");
    vector<uint8_t> b;
    put16(b, static_cast<uint16_t>(s.size()));
    b.insert(b.end(), s.begin(), s.end());
    return b;
}

inline string takeShortString(const vector<uint8_t>& b, size_t& pos) {
    size_t n = static_cast<size_t>(takeNumber(b, pos, 2));
    if (n > b.size() - pos) throw runtime_error("Short string in response");
    string result(b.begin() + pos, b.begin() + pos + n);
    pos += n;
    return result;
}

inline vector<uint8_t> createPayload(const string& label, uint8_t priority = 70) {
    vector<uint8_t> b = shortString("email");
    b.push_back(priority);
    put32(b, static_cast<uint32_t>(label.size()));
    b.insert(b.end(), label.begin(), label.end());
    return b;
}

inline vector<uint8_t> frame(uint16_t command, uint64_t id, const vector<uint8_t>& payload = {}) {
    vector<uint8_t> b = {'T', 'S', 'K', '1', 1, 1};
    put16(b, command);
    put64(b, id);
    put32(b, static_cast<uint32_t>(payload.size()));
    b.insert(b.end(), payload.begin(), payload.end());
    return b;
}

class Connection {
    int fd_ = -1;
public:
    explicit Connection(int fd = -1) : fd_(fd) {}
    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;
    Connection(Connection&& other) noexcept : fd_(other.fd_) { other.fd_ = -1; }
    Connection& operator=(Connection&& other) noexcept {
        if (this != &other) {
            closeSocket();
            fd_ = other.fd_;
            other.fd_ = -1;
        }
        return *this;
    }
    ~Connection() { closeSocket(); }
    void closeSocket() { if (fd_ >= 0) { close(fd_); fd_ = -1; } }
    int fd() const { return fd_; }
    void sendBytes(const vector<uint8_t>& b) const {
        size_t pos = 0;
        while (pos < b.size()) {
            ssize_t n = send(fd_, b.data() + pos, b.size() - pos, MSG_NOSIGNAL);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) throw runtime_error("Failed to send to server");
            pos += static_cast<size_t>(n);
        }
    }
    vector<uint8_t> receiveBytes(size_t count) const {
        vector<uint8_t> b(count);
        size_t pos = 0;
        while (pos < count) {
            ssize_t n = recv(fd_, b.data() + pos, count - pos, 0);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) throw runtime_error("Connection closed or timed out");
            pos += static_cast<size_t>(n);
        }
        return b;
    }
};

inline Connection connectTo(uint16_t port) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) throw runtime_error("socket failed");
    Connection conn(fd);
    timeval timeout{};
    timeout.tv_sec = 3;
    if (setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) < 0 || setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout)) < 0) throw runtime_error("setsockopt failed");
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    inet_pton(AF_INET, "127.0.0.1", &address.sin_addr);
    if (connect(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) < 0) throw runtime_error("connect failed");
    return conn;
}

struct Reply {
    uint8_t type = 0;
    uint16_t command = 0;
    uint64_t requestId = 0;
    vector<uint8_t> payload;
};

inline Reply receive(Connection& conn) {
    vector<uint8_t> header = conn.receiveBytes(20);
    if (header[0] != 'T' || header[1] != 'S' || header[2] != 'K' || header[3] != '1' || header[4] != 1) throw runtime_error("Invalid reply header");
    size_t pos = 6;
    Reply result;
    result.type = header[5];
    result.command = static_cast<uint16_t>(takeNumber(header, pos, 2));
    result.requestId = takeNumber(header, pos, 8);
    size_t size = static_cast<size_t>(takeNumber(header, pos, 4));
    if (size > 1024 * 1024) throw runtime_error("Oversized reply");
    result.payload = conn.receiveBytes(size);
    return result;
}

inline Reply request(Connection& conn, uint16_t command, uint64_t id, const vector<uint8_t>& payload = {}) {
    conn.sendBytes(frame(command, id, payload));
    Reply reply = receive(conn);
    if (reply.command != command || reply.requestId != id) throw runtime_error("Mismatched response");
    return reply;
}

inline Connection connectHello(uint16_t port) {
    Connection conn = connectTo(port);
    Reply reply = request(conn, Hello, 1, {1});
    if (reply.type != 2 || reply.payload != vector<uint8_t>{1}) throw runtime_error("HELLO failed");
    return conn;
}

inline string createTask(Connection& conn, uint64_t id, const string& label) {
    Reply reply = request(conn, Create, id, createPayload(label));
    if (reply.type != 2) throw runtime_error("CREATE failed");
    size_t pos = 0;
    string taskId = takeShortString(reply.payload, pos);
    if (pos != reply.payload.size()) throw runtime_error("Invalid CREATE response");
    return taskId;
}

inline uint8_t taskStatus(const vector<uint8_t>& b) {
    size_t pos = 0;
    takeShortString(b, pos);
    takeShortString(b, pos);
    size_t payloadLength = static_cast<size_t>(takeNumber(b, pos, 4));
    if (payloadLength > b.size() - pos) throw runtime_error("Invalid task payload");
    pos += payloadLength;
    takeNumber(b, pos, 1);
    return static_cast<uint8_t>(takeNumber(b, pos, 1));
}

inline string taskId(const vector<uint8_t>& b) {
    size_t pos = 0;
    return takeShortString(b, pos);
}

inline uint16_t errorCode(const Reply& r) {
    if (r.type != 3) throw runtime_error("Expected an error reply");
    size_t pos = 0;
    return static_cast<uint16_t>(takeNumber(r.payload, pos, 2));
}

inline uint16_t freePort() {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) throw runtime_error("socket failed");
    Connection conn(fd);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = 0;
    if (bind(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) < 0) throw runtime_error("bind port failed");
    socklen_t len = sizeof(address);
    if (getsockname(fd, reinterpret_cast<sockaddr*>(&address), &len) < 0) throw runtime_error("getsockname failed");
    return ntohs(address.sin_port);
}

class TestServer {
    pid_t pid_ = -1;
    uint16_t port_ = 0;
    string directory_;
    string stateFile_;
public:
    TestServer() {
        char tmp[] = "/tmp/pr2-tests-XXXXXX";
        char* path = mkdtemp(tmp);
        if (!path) throw runtime_error("mkdtemp failed");
        directory_ = path;
        stateFile_ = directory_ + "/tasks.dat";
    }
    TestServer(const TestServer&) = delete;
    TestServer& operator=(const TestServer&) = delete;
    ~TestServer() {
        try { stop(); } catch (...) {}
        filesystem::remove_all(directory_);
    }
    string directory() const { return directory_; }
    string stateFile() const { return stateFile_; }
    uint16_t port() const { return port_; }
    pid_t pid() const { return pid_; }
    void start(const vector<string>& extra = {}) {
        stop();
        port_ = freePort();
        vector<string> args = {SERVER_APP_PATH, "--host", "127.0.0.1", "--port", to_string(port_), "--state-file", stateFile_, "--log-level", "error", "--client-timeout", "2", "--shutdown-timeout", "1"};
        args.insert(args.end(), extra.begin(), extra.end());
        pid_t child = fork();
        if (child < 0) throw runtime_error("fork failed");
        if (child == 0) {
            int devnull = open("/dev/null", O_WRONLY);
            if (devnull >= 0) { dup2(devnull, STDOUT_FILENO); dup2(devnull, STDERR_FILENO); close(devnull); }
            vector<char*> argv;
            for (string& s : args) argv.push_back(s.data());
            argv.push_back(nullptr);
            execv(argv[0], argv.data());
            _exit(127);
        }
        pid_ = child;
        for (int i = 0; i < 160; i++) {
            int status = 0;
            if (waitpid(pid_, &status, WNOHANG) == pid_) {
                pid_ = -1;
                throw runtime_error("Server exited during startup");
            }
            try {
                Connection c = connectTo(port_);
                return;
            } catch (...) {}
            this_thread::sleep_for(chrono::milliseconds(25));
        }
        stop();
        throw runtime_error("Server startup timed out");
    }
    void stop(bool force = false) {
        if (pid_ <= 0) return;
        pid_t child = pid_;
        pid_ = -1;
        kill(child, force ? SIGKILL : SIGINT);
        for (int i = 0; i < 160; i++) {
            int status = 0;
            pid_t r = waitpid(child, &status, WNOHANG);
            if (r == child || (r < 0 && errno == ECHILD)) return;
            this_thread::sleep_for(chrono::milliseconds(25));
        }
        kill(child, SIGKILL);
        waitpid(child, nullptr, 0);
        throw runtime_error("Server did not stop after SIGINT");
    }
};

inline int runProgram(const string& path, const vector<string>& args, const string& input, string& output) {
    int inPipe[2], outPipe[2];
    if (pipe(inPipe) != 0) throw runtime_error("pipe failed");
    if (pipe(outPipe) != 0) { close(inPipe[0]); close(inPipe[1]); throw runtime_error("pipe failed"); }
    pid_t child = fork();
    if (child < 0) throw runtime_error("fork failed");
    if (child == 0) {
        dup2(inPipe[0], STDIN_FILENO);
        dup2(outPipe[1], STDOUT_FILENO);
        dup2(outPipe[1], STDERR_FILENO);
        close(inPipe[0]); close(inPipe[1]); close(outPipe[0]); close(outPipe[1]);
        vector<string> values = {path};
        values.insert(values.end(), args.begin(), args.end());
        vector<char*> argv;
        for (string& s : values) argv.push_back(s.data());
        argv.push_back(nullptr);
        execv(argv[0], argv.data());
        _exit(127);
    }
    close(inPipe[0]);
    close(outPipe[1]);
    size_t pos = 0;
    while (pos < input.size()) {
        ssize_t n = write(inPipe[1], input.data() + pos, input.size() - pos);
        if (n <= 0) break;
        pos += static_cast<size_t>(n);
    }
    close(inPipe[1]);
    int status = 0;
    bool exited = false;
    for (int i = 0; i < 200; i++) {
        pid_t r = waitpid(child, &status, WNOHANG);
        if (r == child) { exited = true; break; }
        this_thread::sleep_for(chrono::milliseconds(25));
    }
    if (!exited) { kill(child, SIGKILL); waitpid(child, &status, 0); }
    char buffer[4096];
    ssize_t n;
    while ((n = read(outPipe[0], buffer, sizeof(buffer))) > 0) output.append(buffer, static_cast<size_t>(n));
    close(outPipe[0]);
    if (!exited) throw runtime_error("Child process timed out");
    return WIFEXITED(status) ? WEXITSTATUS(status) : 128;
}

}
#include <algorithm>
#include <atomic>
#include <future>
#include <set>
#include <thread>

using namespace std;
using namespace network_test;

TEST(ServerIntegration, OpenModeCommandsAndRestart) {
    TestServer server;
    ASSERT_NO_THROW(server.start({"--open"}));
    {
        Connection conn = connectHello(server.port());
        EXPECT_EQ(request(conn, Ping, 2).type, 2);
        EXPECT_EQ(createTask(conn, 3, "send report"), "1");
        Reply listed = request(conn, List, 4, {0});
        ASSERT_EQ(listed.type, 2);
        size_t pos = 0;
        EXPECT_EQ(takeNumber(listed.payload, pos, 4), 1u);
        EXPECT_EQ(request(conn, Stats, 5).type, 2);
        EXPECT_EQ(request(conn, Quit, 6).type, 2);
    }
    server.stop();
    ASSERT_TRUE(filesystem::exists(server.stateFile()));
    server.start({"--open"});
    Connection conn = connectHello(server.port());
    Reply got = request(conn, Get, 2, shortString("1"));
    ASSERT_EQ(got.type, 2);
    EXPECT_EQ(taskId(got.payload), "1");
    EXPECT_EQ(createTask(conn, 3, "second task"), "2");
}

TEST(ServerIntegration, ProtectedModeAndThreeFailedTokens) {
    TestServer server;
    string tokens = server.directory() + "/tokens.txt";
    { ofstream out(tokens); out << "# comment\n\nsecret-token\n"; }
    server.start({"--protected", tokens});
    {
        Connection conn = connectHello(server.port());
        EXPECT_EQ(request(conn, Ping, 2).type, 2);
        EXPECT_EQ(errorCode(request(conn, Create, 3, createPayload("blocked"))), 4);
        EXPECT_EQ(errorCode(request(conn, Auth, 4, shortString("wrong"))), 5);
        EXPECT_EQ(request(conn, Auth, 5, shortString("secret-token")).type, 2);
        EXPECT_EQ(createTask(conn, 6, "allowed"), "1");
        EXPECT_EQ(errorCode(request(conn, Auth, 7, shortString("secret-token"))), 11);
    }
    {
        Connection conn = connectHello(server.port());
        for (int i = 2; i < 5; i++) EXPECT_EQ(errorCode(request(conn, Auth, i, shortString("wrong"))), 5);
        char b;
        EXPECT_EQ(recv(conn.fd(), &b, 1, 0), 0);
    }
}

TEST(ServerIntegration, StateTransitionsSurviveRestart) {
    TestServer server;
    server.start({"--open"});
    {
        Connection conn = connectHello(server.port());
        for (int i = 1; i <= 3; i++) EXPECT_EQ(createTask(conn, i + 1, "job " + to_string(i)), to_string(i));
        Reply first = request(conn, StartNext, 5);
        ASSERT_EQ(first.type, 2);
        EXPECT_EQ(taskId(first.payload), "1");
        EXPECT_EQ(request(conn, Complete, 6, shortString("1")).type, 2);
        Reply second = request(conn, StartNext, 7);
        ASSERT_EQ(second.type, 2);
        EXPECT_EQ(taskId(second.payload), "2");
        vector<uint8_t> failure = shortString("2");
        vector<uint8_t> reason = shortString("error");
        failure.insert(failure.end(), reason.begin(), reason.end());
        EXPECT_EQ(request(conn, Fail, 8, failure).type, 2);
        EXPECT_EQ(request(conn, Cancel, 9, shortString("3")).type, 2);
        EXPECT_EQ(errorCode(request(conn, Cancel, 10, shortString("1"))), 7);
    }
    server.stop();
    server.start({"--open"});
    Connection conn = connectHello(server.port());
    for (int i = 1; i <= 3; i++) {
        Reply got = request(conn, Get, i + 1, shortString(to_string(i)));
        ASSERT_EQ(got.type, 2);
        EXPECT_EQ(taskStatus(got.payload), static_cast<uint8_t>(i + 2));
    }
    Reply stats = request(conn, Stats, 6);
    size_t pos = 0;
    EXPECT_EQ(takeNumber(stats.payload, pos, 8), 3u);
    EXPECT_EQ(errorCode(request(conn, StartNext, 7)), 8);
}

TEST(ServerIntegration, PersistAfterForcedStop) {
    TestServer server;
    server.start({"--open"});
    {
        Connection conn = connectHello(server.port());
        EXPECT_EQ(createTask(conn, 2, "saved immediately"), "1");
    }
    server.stop(true);
    server.start({"--open"});
    Connection conn = connectHello(server.port());
    EXPECT_EQ(request(conn, Get, 2, shortString("1")).type, 2);
}

TEST(ServerIntegration, FragmentedAndPipelinedFrames) {
    TestServer server;
    server.start({"--open"});
    Connection conn = connectTo(server.port());
    vector<uint8_t> hello = frame(Hello, 1, {1});
    for (uint8_t b : hello) {
        conn.sendBytes({b});
        this_thread::sleep_for(chrono::milliseconds(1));
    }
    EXPECT_EQ(receive(conn).type, 2);
    vector<uint8_t> combined = frame(Ping, 2);
    vector<uint8_t> next = frame(Stats, 3);
    combined.insert(combined.end(), next.begin(), next.end());
    conn.sendBytes(combined);
    Reply first = receive(conn);
    Reply second = receive(conn);
    EXPECT_EQ(first.command, Ping);
    EXPECT_EQ(second.command, Stats);
    EXPECT_EQ(first.type, 2);
    EXPECT_EQ(second.type, 2);
}

TEST(ServerIntegration, ConcurrentStartNextIssuesTaskOnlyOnce) {
    TestServer server;
    server.start({"--open"});
    {
        Connection conn = connectHello(server.port());
        EXPECT_EQ(createTask(conn, 2, "only one"), "1");
    }
    vector<future<pair<uint8_t, string>>> futures;
    for (int i = 0; i < 8; i++) {
        futures.push_back(async(launch::async, [&server]() {
            Connection conn = connectHello(server.port());
            Reply result = request(conn, StartNext, 2);
            return make_pair(result.type, result.type == 2 ? taskId(result.payload) : string());
        }));
    }
    int successes = 0;
    for (auto& f : futures) {
        auto value = f.get();
        if (value.first == 2) {
            successes++;
            EXPECT_EQ(value.second, "1");
        }
        else EXPECT_EQ(value.first, 3);
    }
    EXPECT_EQ(successes, 1);
}

TEST(ServerIntegration, MultipleClientsCreateUniqueTasks) {
    TestServer server;
    server.start({"--open"});
    vector<future<string>> futures;
    for (int i = 0; i < 8; i++) {
        futures.push_back(async(launch::async, [&server, i]() {
            Connection conn = connectHello(server.port());
            return createTask(conn, 2, "task " + to_string(i));
        }));
    }
    set<string> ids;
    for (auto& f : futures) ids.insert(f.get());
    EXPECT_EQ(ids.size(), 8u);
    Connection conn = connectHello(server.port());
    Reply stats = request(conn, Stats, 2);
    size_t pos = 0;
    EXPECT_EQ(takeNumber(stats.payload, pos, 8), 8u);
}

TEST(ServerIntegration, PayloadLimitAndErrorResponse) {
    TestServer server;
    server.start({"--open", "--max-payload", "64"});
    Connection conn = connectHello(server.port());
    Reply result = request(conn, Create, 2, vector<uint8_t>(65, 'x'));
    EXPECT_EQ(errorCode(result), 9);
}

TEST(ServerIntegration, IdleTimeoutAndDisconnectedClient) {
    TestServer server;
    server.start({"--open", "--client-timeout", "1"});
    Connection idle = connectHello(server.port());
    Connection temporary = connectHello(server.port());
    temporary.closeSocket();
    this_thread::sleep_for(chrono::milliseconds(1400));
    char b;
    EXPECT_EQ(recv(idle.fd(), &b, 1, 0), 0);
    Connection healthy = connectHello(server.port());
    EXPECT_EQ(request(healthy, Ping, 2).type, 2);
}

TEST(ServerIntegration, GracefulShutdownSavesAndDisconnects) {
    TestServer server;
    server.start({"--open"});
    Connection idle = connectHello(server.port());
    EXPECT_EQ(createTask(idle, 2, "persisted"), "1");
    server.stop();
    EXPECT_TRUE(filesystem::exists(server.stateFile()));
    char b;
    EXPECT_EQ(recv(idle.fd(), &b, 1, 0), 0);
    server.start({"--open"});
    Connection restored = connectHello(server.port());
    EXPECT_EQ(request(restored, Get, 2, shortString("1")).type, 2);
}

TEST(ServerIntegration, BrokenStateFileIsRejected) {
    TestServer server;
    { ofstream out(server.stateFile()); out << "corrupted data"; }
    EXPECT_THROW(server.start({"--open"}), runtime_error);
    ifstream in(server.stateFile());
    string first;
    in >> first;
    EXPECT_EQ(first, "corrupted");
}

TEST(ServerIntegration, InvalidServerArgumentsAreRejected) {
    vector<vector<string>> invalid = {{"--port", "70000"}, {"--state-file", "broken.bin"}, {"--log-level", "unknown"}, {"--shutdown-timeout", "0"}};
    for (const auto& args : invalid) {
        string output;
        EXPECT_NE(runProgram(SERVER_APP_PATH, args, "", output), 0);
    }
}

TEST(ClientIntegration, OneShotCommands) {
    TestServer server;
    server.start({"--open"});
    string target = "127.0.0.1:" + to_string(server.port());
    string output;
    EXPECT_EQ(runProgram(CLIENT_APP_PATH, {"--server", target, "ping"}, "", output), 0);
    EXPECT_NE(output.find("PING successful"), string::npos);
    output.clear();
    EXPECT_EQ(runProgram(CLIENT_APP_PATH, {"--server", target, "create", "--type", "email", "--priority", "70", "--payload", "send report"}, "", output), 0);
    EXPECT_NE(output.find("ID: 1"), string::npos);
    output.clear();
    EXPECT_EQ(runProgram(CLIENT_APP_PATH, {"--server", target, "list"}, "", output), 0);
    EXPECT_NE(output.find("email"), string::npos);
}

TEST(ClientIntegration, ShellRunsSeveralCommands) {
    TestServer server;
    server.start({"--open"});
    string target = "127.0.0.1:" + to_string(server.port());
    string output;
    EXPECT_EQ(runProgram(CLIENT_APP_PATH, {"--server", target, "shell"}, "ping\ncreate --type email --priority 70 --payload \"send report\"\nget 1\nlist\nquit\n", output), 0);
    EXPECT_NE(output.find("PING successful"), string::npos);
    EXPECT_NE(output.find("send report"), string::npos);
    EXPECT_NE(output.find("Соединение закрыто"), string::npos);
}

TEST(ClientIntegration, AutomaticAuthenticationWithTokenFile) {
    TestServer server;
    string tokens = server.directory() + "/tokens.txt";
    { ofstream out(tokens); out << "secret-token\n"; }
    server.start({"--protected", tokens});
    string target = "127.0.0.1:" + to_string(server.port());
    string output;
    EXPECT_NE(runProgram(CLIENT_APP_PATH, {"--server", target, "stats"}, "", output), 0);
    output.clear();
    EXPECT_EQ(runProgram(CLIENT_APP_PATH, {"--server", target, "--token-file", tokens, "stats"}, "", output), 0);
    EXPECT_NE(output.find("AUTH successful"), string::npos);
}
