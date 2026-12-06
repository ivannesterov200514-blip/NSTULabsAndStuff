#pragma once
#include <string>
#include <vector>
#include <cstdint>
#include "protocol.h"

using namespace std;

bool parseCommand(const string& commandText, Command& command);
bool executeCommand(int client_sc, Command command, const vector<string>& args, uint64_t& request_id);
void printCommands();
