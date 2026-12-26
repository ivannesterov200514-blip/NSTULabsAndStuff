#pragma once

#include <httplib.h>
#include <nlohmann/json.hpp>
#include <yaml-cpp/yaml.h>
#include <string>

namespace test_support {

using Json = nlohmann::json;

class Contract {
public:
    Contract();
    YAML::Node document() const { return document_; }
    YAML::Node resolve(const YAML::Node& node) const;
    void validate(const YAML::Node& schema, const Json& value, const std::string& path = "$") const;
    void checkResponse(const std::string& method, const std::string& route, const httplib::Response& response) const;

private:
    YAML::Node document_;
};

const Contract& openApi();
Json yamlExample(const YAML::Node& node);

}  // namespace test_support
