#pragma once

#include <httplib.h>
#include <string>
#include "../pool/pool.h"

using namespace std;

string genReqID();
bool isValidReqID(const string& reqID);
httplib::Server::HandlerResponse requestIDMiddleware(const httplib::Request& req, httplib::Response& res);

void sendError(httplib::Response& res, int status, const string& code, const string& message);
void errorHandler(const httplib::Request&, httplib::Response& res);

void healthLive(const httplib::Request&, httplib::Response& res);
void healthReady(const httplib::Request& req, httplib::Response& res, ConnectionPool& pool);
void getStats(const httplib::Request& req, httplib::Response& res, ConnectionPool& pool);
void createTask(const httplib::Request& req, httplib::Response& res, ConnectionPool& pool);
void getTask(const httplib::Request& req, httplib::Response& res, ConnectionPool& pool);
void getTasks(const httplib::Request& req, httplib::Response& res, ConnectionPool& pool);

void claimTask(const httplib::Request& req, httplib::Response& res, ConnectionPool& pool);
void completeTask(const httplib::Request& req, httplib::Response& res, ConnectionPool& pool);
void cancelTask(const httplib::Request& req, httplib::Response& res, ConnectionPool& pool);
void failTask(const httplib::Request& req, httplib::Response& res, ConnectionPool& pool);

httplib::Server::HandlerResponse methodMiddleware(const httplib::Request& req, httplib::Response& res);