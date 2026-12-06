#pragma once
#include <mutex>
#include <string>
#include <unordered_set>
#include "taskmanager.h"

using namespace std;

void handleClient(int client_sc, TaskManager& manager, mutex& managerMutex, bool protectedMode, const unordered_set<string>& allowedTokens);