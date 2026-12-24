#pragma once

#include <string>
#include <cstdint>
#include <nlohmann/json.hpp>
#include "codec.h"

using namespace std;
using json = nlohmann::json;

string statusToString(uint8_t status);
bool stringToStatus(const string& status, uint8_t& result);
string formatTimestamp(uint64_t timestamp);
json taskToJson(const WireTask& task);
json statsToJson(const vector<uint8_t>& payload);
json listToJson(const vector<uint8_t>& payload, uint64_t limit, uint64_t offset);