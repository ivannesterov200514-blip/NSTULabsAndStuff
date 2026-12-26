#include "openapi_contract.h"

#include <gtest/gtest.h>
#include <map>
#include <set>
#include <stdexcept>

using namespace test_support;

TEST(OpenApi, RoutesMethodsAndBearerSecurity) {
    const YAML::Node doc = openApi().document();
    const std::map<std::string, std::set<std::string>> routes{
        {"/api/v1/tasks", {"get", "head", "post"}}, {"/api/v1/tasks/{id}", {"get", "head"}},
        {"/api/v1/tasks/claim", {"post"}}, {"/api/v1/tasks/{id}/complete", {"post"}},
        {"/api/v1/tasks/{id}/fail", {"post"}}, {"/api/v1/tasks/{id}/cancel", {"post"}},
        {"/api/v1/stats", {"get", "head"}}, {"/health/live", {"get", "head"}},
        {"/health/ready", {"get", "head"}}
    };
    ASSERT_EQ(doc["paths"].size(), routes.size());
    EXPECT_EQ(doc["openapi"].as<std::string>().substr(0, 4), "3.1.");
    EXPECT_EQ(doc["components"]["securitySchemes"]["bearerAuth"]["scheme"].as<std::string>(), "bearer");
    std::set<std::string> operationIds;
    for (const auto& route : routes) {
        SCOPED_TRACE(route.first);
        const YAML::Node path = doc["paths"][route.first];
        ASSERT_TRUE(path.IsMap());
        std::set<std::string> methods;
        for (const auto& node : path) {
            std::string method = node.first.as<std::string>();
            if (method == "parameters")
                continue;
            methods.insert(method);
            const YAML::Node operation = node.second;
            EXPECT_TRUE(operationIds.insert(operation["operationId"].as<std::string>()).second);
            if (route.first.rfind("/health/", 0) == 0) {
                ASSERT_TRUE(operation["security"].IsSequence());
                EXPECT_EQ(operation["security"].size(), 0u);
            } else {
                const YAML::Node security = operation["security"] ? operation["security"] : doc["security"];
                ASSERT_EQ(security.size(), 1u);
                EXPECT_TRUE(security[0]["bearerAuth"].IsSequence());
            }
        }
        EXPECT_EQ(methods, route.second);
        if (route.first.find("{id}") != std::string::npos) {
            ASSERT_TRUE(path["parameters"].IsSequence());
            const YAML::Node parameter = openApi().resolve(path["parameters"][0]);
            EXPECT_EQ(parameter["name"].as<std::string>(), "id");
            EXPECT_TRUE(parameter["required"].as<bool>());
        }
    }
}

static void checkReferences(const YAML::Node& node) {
    if (node.IsMap()) {
        if (node["$ref"])
            EXPECT_NO_THROW(openApi().resolve(node));
        for (const auto& entry : node)
            checkReferences(entry.second);
    } else if (node.IsSequence()) {
        for (const auto& entry : node)
            checkReferences(entry);
    }
}

TEST(OpenApi, LocalReferencesExist) {
    checkReferences(openApi().document());
}

TEST(OpenApi, ExamplesMatchSchemas) {
    size_t count = 0;
    for (const auto& route : openApi().document()["paths"]) {
        SCOPED_TRACE(route.first.as<std::string>());
        for (const auto& operation : route.second) {
            if (operation.first.as<std::string>() == "parameters")
                continue;
            for (const auto& response : operation.second["responses"]) {
                const YAML::Node definition = openApi().resolve(response.second);
                if (!definition["content"])
                    continue;
                const YAML::Node content = definition["content"]["application/json"];
                if (content["example"]) {
                    EXPECT_NO_THROW(openApi().validate(content["schema"], yamlExample(content["example"])));
                    count++;
                }
                if (content["examples"]) {
                    for (const auto& example : content["examples"]) {
                        EXPECT_NO_THROW(openApi().validate(content["schema"], yamlExample(example.second["value"])));
                        count++;
                    }
                }
            }
        }
    }
    EXPECT_GT(count, 20u);
}

TEST(OpenApi, CreateRequestConstraints) {
    const YAML::Node create = openApi().document()["components"]["schemas"]["TaskCreate"];
    Json body{{"type", std::string(64, 'x')}, {"payload", ""}, {"priority", 100}};
    EXPECT_NO_THROW(openApi().validate(create, body));
    for (const Json& value : {Json(true), Json(101), Json(-1), Json(1.0)}) {
        body["priority"] = value;
        EXPECT_THROW(openApi().validate(create, body), std::invalid_argument);
    }
    body["priority"] = 1;
    body["type"] = std::string(65, 'x');
    EXPECT_THROW(openApi().validate(create, body), std::invalid_argument);
    body["type"] = "x";
    body["id"] = "1";
    EXPECT_THROW(openApi().validate(create, body), std::invalid_argument);
}

TEST(OpenApi, PaginationBounds) {
    auto components = openApi().document()["components"];
    const YAML::Node limit = components["parameters"]["Limit"]["schema"];
    const YAML::Node offset = components["parameters"]["Offset"]["schema"];
    EXPECT_EQ(limit["default"].as<int>(), 50);
    EXPECT_EQ(limit["maximum"].as<int>(), 200);
    EXPECT_EQ(offset["minimum"].as<int>(), 0);
    EXPECT_EQ(components["schemas"]["TaskStatus"]["enum"].size(), 5u);
}
