#include <gtest/gtest.h>
#include "network_test_utils.h"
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
