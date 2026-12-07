#pragma once
#include <mutex>
#include <string>
#include <unordered_set>
#include "taskmanager.h"
#include "codec.h"

using namespace std;

struct ClientSession {
    bool quitRequested = false;
    bool helloDone = false;
    bool authenticated = false;
    int failedAuthAttempts = 0;
};

void processCommand(int client_sc, const Frame& frame, TaskManager& manager, mutex& managerMutex, 
    bool protectedMode, const unordered_set<string>& allowedTokens, ClientSession& session, uint32_t maxPayload, const string& stateFile);