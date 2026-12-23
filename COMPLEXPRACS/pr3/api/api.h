#pragma once

#include <httplib.h>
#include <string>

using namespace std;

string genReqID();
bool isValidReqID(const string& reqID);
httplib::Server::HandlerResponse requestIDMiddleware(const httplib::Request& req, httplib::Response& res);

void sendError(httplib::Response& res, int status, const string& code, const string& message);
void errorHandler(const httplib::Request&, httplib::Response& res);
void healthLive(const httplib::Request&, httplib::Response& res);