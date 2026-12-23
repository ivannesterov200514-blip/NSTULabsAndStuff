#pragma once

#include <unordered_set>
#include "../api/api.h"

unordered_set<string> loadTokens(const std::string& filename);
bool isAuthorized(const httplib::Request& req, const std::unordered_set<std::string>& tokens);
httplib::Server::HandlerResponse authMiddleware(const httplib::Request& req, httplib::Response& res, const unordered_set<string>& tokens);