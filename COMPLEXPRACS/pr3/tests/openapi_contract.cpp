#include "openapi_contract.h"

#include <algorithm>
#include <cctype>
#include <regex>
#include <sstream>
#include <stdexcept>

namespace test_support {
namespace {

void require(bool ok, const std::string& message) {
    if (!ok)
        throw std::invalid_argument(message);
}

bool hasType(const Json& value, const std::string& type) {
    if (type == "object") return value.is_object();
    if (type == "array") return value.is_array();
    if (type == "string") return value.is_string();
    if (type == "integer") return value.is_number_integer();
    if (type == "number") return value.is_number();
    if (type == "boolean") return value.is_boolean();
    if (type == "null") return value.is_null();
    throw std::logic_error("Unknown schema type: " + type);
}

size_t characters(const std::string& text) {
    return static_cast<size_t>(std::count_if(text.begin(), text.end(), [](unsigned char ch) {
        return (ch & 0xC0) != 0x80;
    }));
}

bool numberLess(const Json& lhs, const Json& rhs) {
    if (lhs.is_number_unsigned() && rhs.is_number_integer() && !rhs.is_number_unsigned()) {
        auto signedRight = rhs.get<int64_t>();
        return signedRight >= 0 && lhs.get<uint64_t>() < static_cast<uint64_t>(signedRight);
    }
    if (rhs.is_number_unsigned() && lhs.is_number_integer() && !lhs.is_number_unsigned()) {
        auto signedLeft = lhs.get<int64_t>();
        return signedLeft < 0 || static_cast<uint64_t>(signedLeft) < rhs.get<uint64_t>();
    }
    return lhs < rhs;
}

std::string lower(std::string text) {
    for (char& ch : text)
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return text;
}

}  // namespace

Contract::Contract() : document_(YAML::LoadFile(OPENAPI_PATH)) {}

const Contract& openApi() {
    static const Contract spec;
    return spec;
}

Json yamlExample(const YAML::Node& node) {
    if (node.IsNull())
        return nullptr;
    if (node.IsSequence()) {
        Json result = Json::array();
        for (const auto& item : node)
            result.push_back(yamlExample(item));
        return result;
    }
    if (node.IsMap()) {
        Json result = Json::object();
        for (const auto& item : node)
            result[item.first.as<std::string>()] = yamlExample(item.second);
        return result;
    }
    std::string text = node.Scalar();
    if (node.Tag() == "!" || node.Tag() == "tag:yaml.org,2002:str")
        return text;
    Json scalar = Json::parse(text, nullptr, false);
    if (scalar.is_boolean() || scalar.is_number())
        return scalar;
    return text;
}

YAML::Node Contract::resolve(const YAML::Node& node) const {
    require(node.IsDefined(), "Missing contract entry");
    if (!node.IsMap() || !node["$ref"])
        return node;
    std::string ref = node["$ref"].as<std::string>();
    require(ref.rfind("#/", 0) == 0, "Expected local reference: " + ref);
    YAML::Node target = document_;
    std::istringstream parts(ref.substr(2));
    std::string key;
    while (std::getline(parts, key, '/')) {
        // reset меняет локальный указатель, сохраняя исходный YAML-документ.
        target.reset(static_cast<const YAML::Node&>(target)[key]);
        require(target.IsDefined(), "Broken reference: " + ref);
    }
    return target;
}

// Проверяем ключевые слова схем, которые использует openapi.yaml проекта.
void Contract::validate(const YAML::Node& input, const Json& value, const std::string& path) const {
    const YAML::Node schema = resolve(input);
    if (auto type = schema["type"]) {
        bool ok = false;
        if (type.IsSequence()) {
            for (const auto& variant : type)
                if (hasType(value, variant.as<std::string>()))
                    ok = true;
        } else {
            ok = hasType(value, type.as<std::string>());
        }
        require(ok, path + ": wrong JSON type");
    }
    if (auto constant = schema["const"])
        require(value == yamlExample(constant), path + ": unexpected value");
    if (auto choices = schema["enum"]) {
        bool ok = false;
        for (const auto& choice : choices)
            if (value == yamlExample(choice))
                ok = true;
        require(ok, path + ": value outside enum");
    }

    if (value.is_string()) {
        const auto& text = value.get_ref<const std::string&>();
        if (auto min = schema["minLength"])
            require(characters(text) >= min.as<size_t>(), path + ": string too short");
        if (auto max = schema["maxLength"])
            require(characters(text) <= max.as<size_t>(), path + ": string too long");
        if (auto pattern = schema["pattern"])
            require(std::regex_search(text, std::regex(pattern.as<std::string>())), path + ": pattern mismatch");
    }
    if (value.is_number()) {
        if (auto min = schema["minimum"])
            require(!numberLess(value, yamlExample(min)), path + ": number below minimum");
        if (auto max = schema["maximum"])
            require(!numberLess(yamlExample(max), value), path + ": number above maximum");
    }
    if (value.is_array()) {
        if (auto max = schema["maxItems"])
            require(value.size() <= max.as<size_t>(), path + ": too many items");
        if (auto items = schema["items"]) {
            for (size_t i = 0; i < value.size(); ++i)
                validate(items, value[i], path + "[" + std::to_string(i) + "]");
        }
    }
    if (value.is_object()) {
        if (auto required = schema["required"]) {
            for (const auto& key : required)
                require(value.contains(key.as<std::string>()), path + ": missing " + key.as<std::string>());
        }
        const YAML::Node properties = schema["properties"];
        if (properties || schema["additionalProperties"]) {
            for (const auto& item : value.items()) {
                if (properties && properties[item.key()])
                    validate(properties[item.key()], item.value(), path + "." + item.key());
                else if (schema["additionalProperties"])
                    require(schema["additionalProperties"].as<bool>(), path + ": unexpected " + item.key());
            }
        }
    }
    if (auto branches = schema["allOf"]) {
        for (const auto& branch : branches)
            validate(branch, value, path);
    }
    if (auto condition = schema["if"]) {
        bool matches = true;
        try {
            validate(condition, value, path);
        } catch (const std::invalid_argument&) {
            matches = false;
        }
        if (auto branch = schema[matches ? "then" : "else"])
            validate(branch, value, path);
    }
}

void Contract::checkResponse(const std::string& method, const std::string& route, const httplib::Response& response) const {
    auto definition = resolve(document_["paths"][route][lower(method)]["responses"][std::to_string(response.status)]);
    const YAML::Node entry = definition;
    if (auto headers = entry["headers"]) {
        for (const auto& header : headers) {
            std::string name = header.first.as<std::string>();
            const YAML::Node spec = resolve(header.second);
            bool exists = response.has_header(name);
            if (spec["required"] && spec["required"].as<bool>())
                require(exists, route + ": missing header " + name);
            if (exists)
                validate(spec["schema"], response.get_header_value(name), name);
        }
    }
    if (method == "HEAD" || !entry["content"]) {
        require(response.body.empty(), route + ": expected empty body");
        return;
    }
    auto content = lower(response.get_header_value("Content-Type"));
    content.erase(std::remove_if(content.begin(), content.end(), [](unsigned char ch) { return std::isspace(ch); }), content.end());
    require(content.rfind("application/json;", 0) == 0 && content.find("charset=utf-8") != std::string::npos, route + ": wrong Content-Type");
    validate(entry["content"]["application/json"]["schema"], Json::parse(response.body));
}

}  // namespace test_support
