#include <iostream>
#include <httplib.h>
#include <nlohmann/json.hpp>
#include <random>
#include <sstream>
#include <iomanip>
#include <cstdint>

using namespace std;
using json = nlohmann::json;

string genReqID();
bool isValidReqID(const string& reqID);
void healthLive(const httplib::Request& req, httplib::Response& res);