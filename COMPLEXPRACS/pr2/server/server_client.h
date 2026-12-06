#pragma once
#include <mutex>
#include <atomic>
#include <string>
#include <unordered_set>
#include "taskmanager.h"
#include "server_config.h"

using namespace std;

void handleClient(int client_sc, TaskManager& manager, mutex& managerMutex, const ServerConfig& config, const unordered_set<string>& allowedTokens, const atomic<bool>& stopping);
