#include <gtest/gtest.h>
#include "api/api.h"
#include "auth/auth.h"
#include "mapping/mapping.h"
#include "config/config.h"
#include "codec.h"
#include <iostream>
#include <fstream>
#include <stdexcept>
#include <vector>
#include <functional>
#include <cstdlib>
#include <utility>
#include <unistd.h>

using namespace std;

TEST(Mapping, TimestampStatusPaginationAndStats) {
    EXPECT_TRUE(formatTimestamp(0) == "1970-01-01T00:00:00.000Z") << "Unix epoch";
    EXPECT_TRUE(formatTimestamp(1704067200123ULL) == "2024-01-01T00:00:00.123Z") << "Milliseconds and UTC";

    const vector<string> statuses = {"queued", "running", "completed", "failed", "cancelled"};

    for (uint8_t i = 1; i <= 5; i++) {
        uint8_t value = 0;
        EXPECT_TRUE(statusToString(i) == statuses[i - 1]) << "Numeric status";
        EXPECT_TRUE(stringToStatus(statuses[i - 1], value) && value == i) << "String status";
    }

    uint8_t value = 0;
    EXPECT_TRUE(!stringToStatus("unknown", value)) << "Unknown status";
    EXPECT_THROW(statusToString(6), exception) << "Invalid numeric status";

    WireTask task{"1", "email", "Привет", 50, 1, 1704067200123ULL, 1704067200123ULL, ""};
    json mapped = taskToJson(task);

    EXPECT_TRUE(mapped["id"] == "1") << "ID stays a string";
    EXPECT_TRUE(mapped["payload"] == "Привет") << "UTF-8 payload";
    EXPECT_TRUE(mapped["error"].is_null()) << "Queued task error is null";
    EXPECT_TRUE(mapped["created_at"] == "2024-01-01T00:00:00.123Z") << "Task timestamp";

    task.status = 4;
    task.error = "Ошибка";
    EXPECT_TRUE(taskToJson(task)["error"] == "Ошибка") << "Failed task error";

    // LIST из трёх задач, затем выбираем одну запись.
    vector<uint8_t> bytes;
    writeU32(bytes, 3);

    for (int i = 1; i <= 3; i++) {
        task.id = to_string(i);
        writeTask(bytes, task);
    }

    json page = listToJson(bytes, 1, 1);
    EXPECT_TRUE(page["items"].size() == 1 && page["items"][0]["id"] == "2") << "Middle page";
    EXPECT_TRUE(page["pagination"]["total"] == 3 && page["pagination"]["has_more"] == true) << "Full total";
    EXPECT_TRUE(listToJson(bytes, 2, 2)["pagination"]["has_more"] == false) << "Last page";

    json empty = listToJson(bytes, 200, 999);
    EXPECT_TRUE(empty["items"].empty() && empty["pagination"]["total"] == 3) << "Offset beyond list";

    bytes.push_back(0);
    EXPECT_THROW(listToJson(bytes, 1, 0), exception) << "Trailing bytes";

    vector<uint8_t> stats;
    for (int i = 0; i < 6; i++)
        writeU64(stats, 0);

    writeBool(stats, false);
    EXPECT_TRUE(statsToJson(stats)["max_priority"].is_null()) << "Empty stats";
}

TEST(Auth, LoadsAndChecksClientTokens) {
    char name[] = "/tmp/pr3-tokens-XXXXXX";
    int fd = mkstemp(name);

    ASSERT_NE(fd, -1) << "Create temporary token file";
    close(fd);

    try {
        {
            ofstream file(name);
            file << "  # comment\n\n  token-one  \r\n\ttoken-two\t\ntoken-one\n";
        }

        auto tokens = loadTokens(name);
        EXPECT_TRUE(tokens.size() == 2 && tokens.count("token-one") == 1) << "Trim and deduplicate tokens";

        httplib::Request req;
        req.path = "/api/v1/stats";

        EXPECT_TRUE(!isAuthorized(req, tokens)) << "Missing authorization";

        req.set_header("Authorization", "Bearer token-one");
        EXPECT_TRUE(isAuthorized(req, tokens)) << "Valid token";

        httplib::Request invalid;
        invalid.set_header("Authorization", "Bearer wrong");

        EXPECT_TRUE(!isAuthorized(invalid, tokens)) << "Wrong token";

        httplib::Request scheme;
        scheme.set_header("Authorization", "Basic token-one");
        EXPECT_TRUE(!isAuthorized(scheme, tokens)) << "Wrong scheme";

        {
            ofstream file(name);
            file << "# no usable tokens\n";
        }

        EXPECT_THROW(loadTokens(name), exception) << "Empty token file";

    } catch (...) {
        unlink(name);
        throw;
    }

    unlink(name);
    EXPECT_THROW(loadTokens(name), exception) << "Missing token file";
}

TEST(Middleware, RequestIdErrorsAndMethodHandling) {
    EXPECT_TRUE(isValidReqID("abc-123_")) << "Valid request ID";
    EXPECT_TRUE(!isValidReqID("") && !isValidReqID("a b") && !isValidReqID(string(65, 'a'))) << "Invalid request ID";

    httplib::Request req;
    httplib::Response res;

    req.set_header("X-Request-ID", "unit-123");
    requestIDMiddleware(req, res);

    EXPECT_TRUE(res.get_header_value("X-Request-ID") == "unit-123") << "Echo request ID";

    sendError(res, 422, "validation_failed", "Ошибка");
    json body = json::parse(res.body);

    EXPECT_TRUE(res.status == 422) << "Error HTTP status";
    EXPECT_TRUE(body["error"]["request_id"] == "unit-123" && body["error"]["details"].is_null()) << "Error format";

    httplib::Request invalid;
    httplib::Response generated;
    invalid.set_header("X-Request-ID", "invalid value");
    requestIDMiddleware(invalid, generated);
    EXPECT_TRUE(isValidReqID(generated.get_header_value("X-Request-ID"))) << "Generated request ID";

    httplib::Request method;
    httplib::Response methodRes;
    method.path = "/api/v1/tasks";
    method.method = "DELETE";

    EXPECT_TRUE(methodMiddleware(method, methodRes) == httplib::Server::HandlerResponse::Handled) << "Wrong method";
    EXPECT_TRUE(methodRes.status == 405 && methodRes.has_header("Allow")) << "405 Allow";

    httplib::Request noToken;
    httplib::Response noTokenRes;
    noToken.path = "/api/v1/tasks";
    authMiddleware(noToken, noTokenRes, {"test-token"});

    EXPECT_TRUE(noTokenRes.status == 401 && noTokenRes.get_header_value("WWW-Authenticate") == "Bearer") << "401 challenge";

    noToken.path = "/health/live";
    httplib::Response health;
    EXPECT_TRUE(authMiddleware(noToken, health, {"test-token"}) == httplib::Server::HandlerResponse::Unhandled) << "Public health";
}

static AppConfig configFrom(vector<string> args) {
    vector<char*> argv;
    for (string& arg : args)
        argv.push_back(arg.data());

    return loadConfig(static_cast<int>(argv.size()), argv.data());
}

TEST(Config, DefaultsAndInvalidArguments) {
    AppConfig config = configFrom({"web_api"});
    EXPECT_TRUE(config.listenPort == 8081 && config.pool.minConnections == 2) << "Config defaults";
    EXPECT_TRUE(config.maxRequestBody == 1024 * 1024) << "Default max body";

    config = configFrom({"web_api", "--port", "9090", "--response-timeout", "3", "--read-timeout", "2", "--acquire-timeout", "120"});
    EXPECT_TRUE(config.listenPort == 9090 && config.pool.readTimeout == 2 && config.pool.writeTimeout == 3) << "Config flags";
    EXPECT_TRUE(config.pool.acquireTimeout == 120) << "Acquire timeout";

    EXPECT_THROW(configFrom({"web_api", "--port", "65536"}), exception) << "Invalid port";
    EXPECT_THROW(configFrom({"web_api", "--min-connections", "4", "--max-connections", "2"}), exception) << "Invalid pool bounds";
    EXPECT_THROW(configFrom({"web_api", "--read-timeout", "-1"}), exception) << "Invalid timeout";
    EXPECT_THROW(configFrom({"web_api", "--port"}), exception) << "Missing value";
    EXPECT_THROW(configFrom({"web_api", "--unknown", "1"}), exception) << "Unknown flag";
}

