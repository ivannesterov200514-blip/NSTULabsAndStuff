#include "test_process.h"

#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <netinet/in.h>
#include <signal.h>
#include <spawn.h>
#include <stdexcept>
#include <system_error>
#include <sys/socket.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <utility>

extern char** environ;

namespace test_support {

void waitBriefly() {
    std::this_thread::sleep_for(30ms);
}

TempDir::TempDir() {
    char pattern[] = "/tmp/pr3-gtest-XXXXXX";
    const char* path = mkdtemp(pattern);
    if (!path)
        throw std::system_error(errno, std::generic_category(), "mkdtemp");
    path_ = path;
}

TempDir::~TempDir() {
    std::error_code error;
    std::filesystem::remove_all(path_, error);
}

std::string TempDir::file(const std::string& name) const {
    return path_ + "/" + name;
}

void writeFile(const std::string& path, const std::string& contents) {
    std::ofstream out(path);
    out << contents;
    out.close();
    if (!out)
        throw std::runtime_error("Cannot write " + path);
}

Process::Process(std::vector<std::string> arguments, std::string log, bool setBackendToken, std::optional<std::string> token)
    : logPath_(std::move(log)) {
    std::vector<char*> argv;
    for (auto& arg : arguments)
        argv.push_back(arg.data());
    argv.push_back(nullptr);

    // Токен меняется только в окружении дочернего процесса.
    std::vector<std::string> environment;
    for (char** item = environ; *item; ++item) {
        std::string value = *item;
        if (!setBackendToken || value.rfind("BACKEND_TOKEN=", 0) != 0)
            environment.push_back(std::move(value));
    }
    if (setBackendToken && token)
        environment.push_back("BACKEND_TOKEN=" + *token);

    std::vector<char*> env;
    for (auto& value : environment)
        env.push_back(value.data());
    env.push_back(nullptr);

    posix_spawn_file_actions_t actions;
    int error = posix_spawn_file_actions_init(&actions);
    if (error != 0)
        throw std::system_error(error, std::generic_category(), "posix_spawn_file_actions_init");

    error = posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, logPath_.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (error == 0)
        error = posix_spawn_file_actions_adddup2(&actions, STDOUT_FILENO, STDERR_FILENO);
    if (error == 0)
        error = posix_spawn(&pid_, argv[0], &actions, nullptr, argv.data(), env.data());

    posix_spawn_file_actions_destroy(&actions);
    if (error != 0)
        throw std::system_error(error, std::generic_category(), arguments.front());
}

Process::~Process() {
    terminate();
    if (!waitFor(5s) && pid_ > 0) {
        kill(pid_, SIGKILL);
        while (waitpid(pid_, nullptr, 0) < 0 && errno == EINTR) {}
    }
}

bool Process::pollExit() {
    if (pid_ <= 0)
        return true;
    int status = 0;
    pid_t result = waitpid(pid_, &status, WNOHANG);
    if (result == 0 || (result < 0 && errno == EINTR))
        return false;
    pid_ = -1;
    if (result < 0)
        exitCode_ = -1;
    else if (WIFEXITED(status))
        exitCode_ = WEXITSTATUS(status);
    else if (WIFSIGNALED(status))
        exitCode_ = 128 + WTERMSIG(status);
    else
        exitCode_ = -1;
    return true;
}

bool Process::running() {
    return !pollExit();
}

void Process::terminate() {
    if (running())
        kill(pid_, SIGTERM);
}

std::optional<int> Process::waitFor(std::chrono::milliseconds timeout) {
    eventually([&] { return pollExit(); }, timeout);
    return exitCode_;
}

std::string Process::log() const {
    std::ifstream in(logPath_);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

int listenLoopback(int& port) {
    int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0)
        throw std::system_error(errno, std::generic_category(), "socket");

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(static_cast<uint16_t>(port));
    socklen_t size = sizeof(address);

    if (bind(fd, reinterpret_cast<sockaddr*>(&address), size) < 0 ||
        listen(fd, 16) < 0 ||
        getsockname(fd, reinterpret_cast<sockaddr*>(&address), &size) < 0) {
        int error = errno;
        close(fd);
        throw std::system_error(error, std::generic_category(), "listen on loopback");
    }
    port = ntohs(address.sin_port);
    return fd;
}

int freePort() {
    int port = 0;
    close(listenLoopback(port));
    return port;
}

bool canConnect(int port) {
    int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0)
        return false;
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(static_cast<uint16_t>(port));
    bool ok = connect(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0;
    close(fd);
    return ok;
}

}  // namespace test_support
