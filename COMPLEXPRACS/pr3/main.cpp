#include <iostream>
#include <httplib.h>
#include <nlohmann/json.hpp>

using namespace std;
using json = nlohmann::json;

void makeResponce (const httplib::Request& req, httplib::Response& res) {
    
}

int main() {
    httplib::Server server;
    server.listen("0.0.0.0", 8080);


    return 0;
}