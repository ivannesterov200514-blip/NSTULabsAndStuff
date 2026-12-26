#include "fake_backend.h"
#include "openapi_contract.h"
#include "test_process.h"

#include <gtest/gtest.h>
#include <algorithm>
#include <chrono>
#include <future>
#include <iostream>
#include <memory>
#include <optional>
#include <regex>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>
#include <utility>

using namespace test_support;

namespace {

using Response = httplib::Response;
constexpr char httpToken[] = "fixture-http-token";
constexpr char tasks[] = "/api/v1/tasks";
constexpr char stats[] = "/api/v1/stats";
constexpr char ready[] = "/health/ready";
constexpr char live[] = "/health/live";
constexpr char claim[] = "/api/v1/tasks/claim";

Json jsonBody(const Response& response) {
    return Json::parse(response.body);
}

class WebIntegration : public testing::Test {
protected:
    void SetUp() override {
        backendPort = freePort();
        do {
            webPort = freePort();
        } while (webPort == backendPort);
        writeFile(tmp.file("http_tokens.txt"), std::string("# test tokens\n  ") + httpToken + "  \n");
        writeFile(tmp.file("backend_tokens.txt"), std::string(serviceToken) + "\n");
    }

    void TearDown() override {
        if (HasFailure())
            std::cerr << logs();
        web.reset();
        tcp.reset();
        fake.reset();
    }

    void startTcp(bool protectedMode = true) {
        if (tcp)
            tcp.reset();
        std::vector<std::string> args{
            PR2_SERVER_BIN, "--host", "127.0.0.1", "--port", std::to_string(backendPort),
            "--state-file", tmp.file("tasks.dat"), "--client-timeout", "30",
            "--shutdown-timeout", "2"
        };
        if (protectedMode)
            args.insert(args.end(), {"--protected", tmp.file("backend_tokens.txt")});
        else
            args.push_back("--open");
        tcp = std::make_unique<Process>(std::move(args), tmp.file("tcp.log"));
        if (!eventually([&] {
                if (!tcp->running())
                    throw std::runtime_error("server_app exited\n" + logs());
                return canConnect(backendPort);
            }))
            throw std::runtime_error("TCP server did not start\n" + logs());
    }

    void startWeb(std::optional<std::string> token = serviceToken, const std::vector<std::string>& extra = {}) {
        std::vector<std::string> args{
            WEB_API_BIN, "--host", "127.0.0.1", "--port", std::to_string(webPort),
            "--backend", "127.0.0.1:" + std::to_string(backendPort),
            "--token-file", tmp.file("http_tokens.txt"),
            "--health-interval", "1", "--log-level", "info"
        };
        args.insert(args.end(), extra.begin(), extra.end());
        web = std::make_unique<Process>(std::move(args), tmp.file("web.log"), true, token);
        if (!eventually([&] {
                if (!web->running())
                    throw std::runtime_error("web_api exited\n" + logs());
                auto response = tryRequest("GET", live, {}, std::nullopt);
                return response && response->status == 200;
            }, 15s))
            throw std::runtime_error("HTTP server did not start\n" + logs());
    }

    void waitReady(int status = 200) const {
        if (!eventually([&] {
                auto response = tryRequest("GET", ready, {}, std::nullopt);
                return response && response->status == status;
            }, 15s))
            throw std::runtime_error("Readiness did not become " + std::to_string(status) + "\n" + logs());
    }

    httplib::Result tryRequest(const std::string& method, const std::string& path, const std::string& body = {},
                                      std::optional<std::string> token = httpToken, const httplib::Headers& headers = {}) const {
        httplib::Client client("127.0.0.1", webPort);
        // Одновременные клиенты могут ждать свободного места в очереди TCP.
        client.set_connection_timeout(3, 0);
        client.set_read_timeout(10, 0);
        client.set_write_timeout(3, 0);
        httplib::Request request;
        request.method = method;
        request.path = path;
        request.body = body;
        request.headers = headers;
        request.set_header("Connection", "close");
        if (token && !request.has_header("Authorization"))
            request.set_header("Authorization", "Bearer " + *token);
        return client.send(request);
    }

    Response request(const std::string& method, const std::string& path, const std::string& body = {},
                     std::optional<std::string> token = httpToken, const httplib::Headers& headers = {}) const {
        auto result = tryRequest(method, path, body, token, headers);
        if (!result)
            throw std::runtime_error(method + " " + path + ": " + httplib::to_string(result.error()));
        return std::move(*result);
    }

    Response expect(const std::string& method, const std::string& path, int status, const std::string& body = {},
                    const std::string& route = {}, std::optional<std::string> token = httpToken, const httplib::Headers& headers = {}) const {
        Response result = request(method, path, body, token, headers);
        if (result.status != status)
            throw std::runtime_error(method + " " + path + ": expected " + std::to_string(status) +
                                     ", got " + std::to_string(result.status) + " " + result.body);
        EXPECT_TRUE(std::regex_match(result.get_header_value("X-Request-ID"), std::regex("[A-Za-z0-9_-]{1,64}")));
        if (!route.empty())
            openApi().checkResponse(method, route, result);
        return result;
    }

    Response error(const std::string& method, const std::string& path, int status, const std::string& code,
                   const std::string& body = {}, std::optional<std::string> token = httpToken, const httplib::Headers& headers = {}) const {
        auto result = expect(method, path, status, body, {}, token, headers);
        EXPECT_EQ(result.get_header_value("Content-Type").find("application/json"), 0u);
        const auto info = jsonBody(result).at("error");
        EXPECT_EQ(info.size(), 4u);
        EXPECT_EQ(info.at("code"), code);
        EXPECT_EQ(info.at("request_id"), result.get_header_value("X-Request-ID"));
        EXPECT_TRUE(info.at("message").is_string());
        EXPECT_TRUE(info.at("details").is_null());
        return result;
    }

    std::string create(int priority = 50, const std::string& payload = "test", const std::string& type = "email") const {
        Json body{{"type", type}, {"payload", payload}, {"priority", priority}};
        auto response = expect("POST", tasks, 201, body.dump(), tasks, httpToken, jsonHeaders);
        std::string id = jsonBody(response).at("id").get<std::string>();
        EXPECT_EQ(response.get_header_value("Location"), std::string(tasks) + "/" + id);
        return id;
    }

    std::string logs() const {
        return (tcp ? "\nTCP log:\n" + tcp->log() : "") +
               (web ? "\nHTTP log:\n" + web->log() : "");
    }

    const httplib::Headers jsonHeaders{{"Content-Type", "application/json"}};
    TempDir tmp;
    int backendPort = 0, webPort = 0;
    std::unique_ptr<FakeBackend> fake;
    std::unique_ptr<Process> tcp, web;
};

class RealTests : public WebIntegration {
protected:
    void start(const std::vector<std::string>& extra = {}) {
        startTcp();
        startWeb(serviceToken, extra);
        waitReady();
    }
};

TEST_F(RealTests, FullTaskLifecycle) {
    start();
    expect("GET", live, 200, {}, live, std::nullopt);
    expect("GET", ready, 200, {}, ready, std::nullopt);
    expect("HEAD", live, 200, {}, live, std::nullopt);
    auto initial = jsonBody(expect("GET", stats, 200, {}, stats));
    EXPECT_EQ(initial.at("total"), 0);
    EXPECT_TRUE(initial.at("max_priority").is_null());
    expect("POST", claim, 204, {}, claim);

    auto a = create(90, "Привет");
    auto b = create(60);
    auto c = create(10);
    auto path = [](const std::string& id) { return std::string(tasks) + "/" + id; };
    auto task = jsonBody(expect("GET", path(a), 200, {}, "/api/v1/tasks/{id}"));
    EXPECT_EQ(task.at("payload"), "Привет");
    EXPECT_EQ(task.at("status"), "queued");
    EXPECT_TRUE(task.at("error").is_null());
    error("POST", path(a) + "/complete", 409, "invalid_transition");
    error("GET", path("18446744073709551615"), 404, "task_not_found");

    auto started = jsonBody(expect("POST", claim, 200, {}, claim));
    EXPECT_EQ(started.at("id"), a);
    EXPECT_EQ(started.at("status"), "running");
    auto completed = jsonBody(expect("POST", path(a) + "/complete", 200, {}, "/api/v1/tasks/{id}/complete"));
    EXPECT_EQ(completed.at("status"), "completed");
    EXPECT_EQ(jsonBody(expect("POST", claim, 200, {}, claim)).at("id"), b);
    error("POST", path(b) + "/fail", 422, "validation_failed", R"({"error":""})", httpToken, jsonHeaders);
    auto failed = jsonBody(expect("POST", path(b) + "/fail", 200, R"({"error":"Ошибка выполнения"})", "/api/v1/tasks/{id}/fail", httpToken, jsonHeaders));
    EXPECT_EQ(failed.at("error"), "Ошибка выполнения");
    EXPECT_EQ(failed.at("status"), "failed");
    auto cancelled = jsonBody(expect("POST", path(c) + "/cancel", 200, {}, "/api/v1/tasks/{id}/cancel"));
    EXPECT_EQ(cancelled.at("status"), "cancelled");
    expect("POST", claim, 204, {}, claim);

    Json totals{{"total", 3}, {"queued", 0}, {"running", 0}, {"completed", 1},
                {"failed", 1}, {"cancelled", 1}, {"max_priority", nullptr}};
    EXPECT_EQ(jsonBody(expect("GET", stats, 200, {}, stats)), totals);
}

TEST_F(RealTests, HttpAuthorizationAndInputValidation) {
    start({"--max-request-body", "2048"});
    for (const auto& token : {std::optional<std::string>{}, std::optional<std::string>{"wrong"}, std::optional<std::string>{""}}) {
        auto result = error("GET", stats, 401, "unauthorized", {}, token);
        EXPECT_EQ(result.get_header_value("WWW-Authenticate"), "Bearer");
    }
    error("GET", stats, 401, "unauthorized", {}, std::nullopt, {{"Authorization", "Basic wrong"}});
    auto echoed = expect("GET", stats, 200, {}, stats, httpToken, {{"X-Request-ID", "test-123_"}});
    EXPECT_EQ(echoed.get_header_value("X-Request-ID"), "test-123_");
    auto generated = expect("GET", live, 200, {}, live, std::nullopt, {{"X-Request-ID", "bad id"}});
    EXPECT_NE(generated.get_header_value("X-Request-ID"), "bad id");
    auto wrongMethod = error("DELETE", tasks, 405, "method_not_allowed");
    auto allow = wrongMethod.get_header_value("Allow");
    for (auto method : {"GET", "HEAD", "POST"})
        EXPECT_NE(allow.find(method), std::string::npos);
    error("GET", "/api/v1/not-found", 404, "route_not_found");
    error("GET", std::string(tasks) + "/", 404, "route_not_found");

    error("POST", tasks, 415, "unsupported_media_type", "{}");
    error("POST", tasks, 415, "unsupported_media_type", "{}", httpToken, {{"Content-Type", "application/json; charset=latin-1"}});
    error("POST", tasks, 400, "invalid_json", "{", httpToken, jsonHeaders);
    error("POST", tasks, 400, "invalid_json", "{\"type\":\"x\",\"payload\":\"\xff\",\"priority\":1}", httpToken, jsonHeaders);
    error("POST", tasks, 413, "payload_too_large", std::string(2049, ' '), httpToken, jsonHeaders);

    for (const auto* body : {"{}", "[]", R"({"type":"x","priority":1})", R"({"type":"x","payload":"","priority":true})",
                             R"({"type":"x","payload":"","priority":1.0})", R"({"type":"x","payload":"","priority":-1})",
                             R"({"type":"x","payload":"","priority":101})", R"({"type":"x","payload":"","priority":18446744073709551615})",
                             R"({"type":"","payload":"","priority":1})", R"({"type":"x","payload":1,"priority":1})",
                             R"({"type":"x","payload":"","priority":1,"id":"1"})"}) {
        SCOPED_TRACE(body);
        error("POST", tasks, 422, "validation_failed", body, httpToken, jsonHeaders);
    }
    std::string unicodeType;
    for (int i = 0; i < 64; ++i)
        unicodeType += "я";
    Json tooLong{{"type", unicodeType + "я"}, {"payload", ""}, {"priority", 1}};
    error("POST", tasks, 422, "validation_failed", tooLong.dump(), httpToken, jsonHeaders);
    create(0, "", unicodeType);
    create(100);

    for (const auto id : {"abc", "-1", "18446744073709551616", "111111111111111111111"})
        error("GET", std::string(tasks) + "/" + id, 422, "validation_failed");
    error("POST", claim, 422, "validation_failed", "{}", httpToken, jsonHeaders);
    expect("POST", tasks, 201, R"({"type":"x","payload":"","priority":1})", tasks, httpToken,
           {{"Content-Type", "application/json; charset = \"UTF-8\""}});
}

TEST_F(RealTests, Pagination) {
    start();
    std::string last;
    for (int i = 0; i < 5; ++i)
        last = create(i);
    EXPECT_EQ(jsonBody(expect("POST", claim, 200, {}, claim)).at("id"), last);
    auto full = jsonBody(expect("GET", tasks, 200, {}, tasks));
    EXPECT_EQ(full.at("pagination").at("limit"), 50);
    ASSERT_EQ(full.at("items").size(), 5u);

    for (size_t offset : {0, 2, 4, 5, 99}) {
        auto page = jsonBody(expect("GET", std::string(tasks) + "?limit=2&offset=" + std::to_string(offset), 200, {}, tasks));
        Json expected = Json::array();
        for (size_t i = offset; i < std::min(offset + 2, full.at("items").size()); ++i)
            expected.push_back(full.at("items")[i]);
        EXPECT_EQ(page.at("items"), expected);
        Json pagination{{"limit", 2}, {"offset", offset}, {"total", 5}, {"has_more", offset + 2 < 5}};
        EXPECT_EQ(page.at("pagination"), pagination);
    }
    auto filtered = jsonBody(expect("GET", std::string(tasks) + "?status=queued&limit=2&offset=1", 200, {}, tasks));
    ASSERT_EQ(filtered.at("items").size(), 2u);
    EXPECT_EQ(filtered.at("items")[0].at("status"), "queued");
    EXPECT_EQ(filtered.at("items")[1].at("status"), "queued");
    EXPECT_EQ(filtered.at("pagination").at("total"), 4);
    EXPECT_TRUE(filtered.at("pagination").at("has_more").get<bool>());

    auto empty = jsonBody(expect("GET", std::string(tasks) + "?status=failed&limit=200", 200, {}, tasks));
    EXPECT_TRUE(empty.at("items").empty());
    EXPECT_EQ(empty.at("pagination").at("total"), 0);
    for (auto query : {"limit=0", "limit=201", "limit=-1", "limit=1.5", "limit=1&limit=2", "offset=-1",
                       "offset=0.5", "offset=18446744073709551616", "offset=1&offset=2", "status=unknown",
                       "status=queued&status=running", "other=x"}) {
        SCOPED_TRACE(query);
        error("GET", std::string(tasks) + "?" + query, 422, "validation_failed");
    }
}

TEST_F(RealTests, ParallelClients) {
    start({"--max-connections", "4", "--acquire-timeout", "5000"});
    std::vector<std::future<std::string>> jobs;
    for (int i = 0; i < 12; ++i)
        jobs.push_back(std::async(std::launch::async, [&, i] { return create(50, "parallel-" + std::to_string(i)); }));

    std::set<std::string> ids;
    for (size_t i = 0; i < jobs.size(); ++i) {
        auto id = jobs[i].get();
        EXPECT_TRUE(ids.insert(id).second);
        auto task = jsonBody(expect("GET", std::string(tasks) + "/" + id, 200, {}, "/api/v1/tasks/{id}"));
        EXPECT_EQ(task.at("id"), id);
        EXPECT_EQ(task.at("payload"), "parallel-" + std::to_string(i));
    }
    EXPECT_EQ(jsonBody(expect("GET", stats, 200, {}, stats)).at("total"), 12);
}

TEST_F(RealTests, RestartAndRecovery) {
    start();
    std::string id = create();
    tcp->terminate();
    ASSERT_EQ(tcp->waitFor(8s), std::optional<int>(0));
    waitReady(503);
    expect("GET", live, 200, {}, live, std::nullopt);
    expect("GET", ready, 503, {}, ready, std::nullopt);
    error("GET", stats, 503, "backend_unavailable");
    startTcp();
    waitReady();
    expect("GET", std::string(tasks) + "/" + id, 200, {}, "/api/v1/tasks/{id}");
}

TEST_F(RealTests, WrongServiceToken) {
    startTcp();
    startWeb("invalid-service-token");
    expect("GET", live, 200, {}, live, std::nullopt);
    expect("GET", ready, 503, {}, ready, std::nullopt);
    error("GET", stats, 503, "backend_unavailable");
    EXPECT_EQ(web->log().find("invalid-service-token"), std::string::npos);
}

TEST_F(RealTests, MissingServiceTokenOnProtectedBackend) {
    startTcp();
    startWeb(std::nullopt);
    expect("GET", live, 200, {}, live, std::nullopt);
    expect("GET", ready, 503, {}, ready, std::nullopt);
    error("GET", stats, 503, "backend_unavailable");
}

TEST_F(RealTests, MissingServiceTokenOnOpenBackend) {
    startTcp(false);
    startWeb(std::nullopt);
    waitReady();
    expect("GET", stats, 200, {}, stats);
}

class FaultTests : public WebIntegration {
protected:
    void start(const std::vector<std::string>& extra = {}) {
        fake = std::make_unique<FakeBackend>();
        backendPort = fake->port();
        if (backendPort == webPort)
            webPort = freePort();

        std::vector<std::string> args{"--min-connections", "1", "--max-connections", "1"};
        args.insert(args.end(), extra.begin(), extra.end());
        startWeb(serviceToken, args);
        waitReady();
    }
};

struct ReleaseGate {
    FakeBackend& server;
    ~ReleaseGate() { server.releaseGate(); }
};

TEST_F(FaultTests, HandshakeAndPoolReuse) {
    start({"--min-connections", "2", "--max-connections", "3", "--acquire-timeout", "3000"});
    auto initial = fake->snapshot();
    ASSERT_EQ(initial.opened(), 2u);
    EXPECT_EQ(initial.count(Hello), 2);
    EXPECT_EQ(initial.count(Auth), 2);
    fake->delayGet(80ms);

    std::vector<std::future<Response>> jobs;
    for (int i = 1; i <= 12; ++i)
        jobs.push_back(std::async(std::launch::async, [&, i] {
            return request("GET", std::string(tasks) + "/" + std::to_string(i));
        }));
    for (size_t i = 0; i < jobs.size(); ++i) {
        auto response = jobs[i].get();
        ASSERT_EQ(response.status, 200) << response.body;
        EXPECT_EQ(jsonBody(response).at("id"), std::to_string(i + 1));
        EXPECT_EQ(jsonBody(response).at("payload"), "payload-" + std::to_string(i + 1));
    }

    auto snapshot = fake->snapshot();
    EXPECT_LE(snapshot.peak, 3);
    EXPECT_LE(snapshot.opened(), 3u);
    EXPECT_EQ(snapshot.count(Get), 12);
    for (const auto& commands : snapshot.sessions) {
        ASSERT_GE(commands.size(), 2u);
        EXPECT_EQ(commands[0], Hello);
        EXPECT_EQ(commands[1], Auth);
        EXPECT_EQ(std::count(commands.begin(), commands.end(), Hello), 1);
        EXPECT_EQ(std::count(commands.begin(), commands.end(), Auth), 1);
    }
    EXPECT_TRUE(eventually([&] { return fake->snapshot().count(Ping) > snapshot.count(Ping); }, 5s));
}

TEST_F(FaultTests, BrokenFramesAreRejectedAndConnectionReplaced) {
    start();
    for (auto fault : {Fault::WrongId, Fault::WrongMagic, Fault::TrailingByte, Fault::InvalidUtf8}) {
        auto before = fake->snapshot().opened();
        bool utf8 = fault == Fault::InvalidUtf8;
        fake->faultOnce(utf8 ? Get : Stats, fault);
        error("GET", utf8 ? "/api/v1/tasks/1" : stats, 502, "backend_protocol_error");
        ASSERT_TRUE(eventually([&] { return fake->snapshot().opened() > before; }));
        waitReady();
        expect("GET", stats, 200, {}, stats);
    }
}

TEST_F(FaultTests, ReadTimeoutIncludesEntireFrame) {
    start({"--read-timeout", "1"});
    fake->faultOnce(Stats, Fault::SlowChunks);
    auto startTime = Clock::now();
    error("GET", stats, 504, "backend_timeout");
    EXPECT_LT(Clock::now() - startTime, 3500ms);
    waitReady();
}

TEST_F(FaultTests, CreateIsNotRetriedAfterConnectionDrops) {
    start();
    int before = fake->snapshot().count(Create);
    fake->faultOnce(Create, Fault::Drop);
    error("POST", tasks, 503, "backend_unavailable", R"({"type":"x","payload":"test","priority":10})", httpToken, jsonHeaders);
    waitReady();
    EXPECT_EQ(fake->snapshot().count(Create), before + 1);
}

TEST_F(FaultTests, AcquireTimeoutAndQueueLimit) {
    start({"--max-waiters", "1", "--acquire-timeout", "800", "--read-timeout", "6"});
    fake->faultOnce(Stats, Fault::Gate);
    auto first = std::async(std::launch::async, [&] { return request("GET", stats); });
    std::future<Response> waiter;
    ReleaseGate guard{*fake};
    ASSERT_TRUE(fake->waitUntilEntered(3s));
    auto started = Clock::now();
    waiter = std::async(std::launch::async, [&] { return request("GET", stats); });
    std::this_thread::sleep_for(120ms);
    auto instant = error("GET", stats, 503, "backend_pool_exhausted");
    EXPECT_EQ(instant.get_header_value("Retry-After"), "1");
    auto queued = waiter.get();
    EXPECT_EQ(queued.status, 503);
    EXPECT_EQ(queued.get_header_value("Retry-After"), "1");
    EXPECT_EQ(jsonBody(queued).at("error").at("code"), "backend_pool_exhausted");
    EXPECT_GE(Clock::now() - started, 500ms);
    EXPECT_EQ(first.wait_for(0ms), std::future_status::timeout);
    EXPECT_EQ(fake->snapshot().opened(), 1u);
    fake->releaseGate();
    EXPECT_EQ(first.get().status, 200);
}

TEST_F(FaultTests, NewConnectionRespectsAcquireDeadline) {
    start({"--max-connections", "2", "--acquire-timeout", "350", "--read-timeout", "6"});
    fake->faultOnce(Stats, Fault::Gate);
    auto first = std::async(std::launch::async, [&] { return request("GET", stats); });
    ReleaseGate guard{*fake};
    ASSERT_TRUE(fake->waitUntilEntered(3s));
    fake->faultOnce(Hello, Fault::Delay);
    auto started = Clock::now();
    error("GET", stats, 503, "backend_pool_exhausted");
    EXPECT_LT(Clock::now() - started, 1500ms);
    fake->releaseGate();
    EXPECT_EQ(first.get().status, 200);
}

TEST_F(FaultTests, IdleConnectionIsReplaced) {
    start({"--idle-timeout", "2", "--health-interval", "10"});
    auto before = fake->snapshot().opened();
    ASSERT_TRUE(eventually([&] { return fake->snapshot().opened() > before; }));
    waitReady();
    expect("GET", stats, 200, {}, stats);
}

TEST_F(FaultTests, ShutdownWithRequestInFlight) {
    start({"--shutdown-timeout", "1", "--read-timeout", "10"});
    fake->faultOnce(Stats, Fault::Gate);
    auto first = std::async(std::launch::async, [&] { return tryRequest("GET", stats); });
    ReleaseGate guard{*fake};
    ASSERT_TRUE(fake->waitUntilEntered(3s));
    web->terminate();
    EXPECT_EQ(web->waitFor(5s), std::optional<int>(0));
    fake->releaseGate();
    auto response = first.get();
    if (response)
        EXPECT_EQ(response->status, 503);
}

}