#include "api.h"

string genReqID() {
    random_device rd;
    thread_local mt19937_64 gen(random_device{}());
    uint64_t number = gen();

    stringstream ss;
    ss << hex << setw(16) << setfill('0') << number;
    return ss.str();
}

bool isValidReqID(const string& reqID) {

}

void healthLive(const httplib::Request& req, httplib::Response& res) {
    if (req.has_header("X-Request-ID")) {
        string reqID = req.get_header_value("X-Request-ID");
        res.set_header("X-Request-ID", reqID);
    } else 
        res.set_header("X-Request-ID", genReqID());

    json data;
    data["status"] = "ok";
    res.status = 200;

    string body = data.dump();
    res.set_content(body, "application/json; charset=utf-8");
}