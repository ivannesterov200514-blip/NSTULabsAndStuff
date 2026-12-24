#pragma once
#include <httplib.h>
#include <string>
#include "../backend/backend.h"

using namespace std;

void startRequestLog();
void logRequest(const httplib::Request& req, const httplib::Response& res, const string& level);
void recordBackendLog(BackendResult result, int fd, long long waitMs);