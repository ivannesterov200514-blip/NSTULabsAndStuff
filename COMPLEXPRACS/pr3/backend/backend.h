#pragma once
#include <string>
#include "codec.h"

enum class BackendResult {
    Ok,
    Unavailable,
    Timeout,
    ProtocolError,
    PoolExhausted
};

int openBackendConnection(const string& serverAddress, int connectTimeout, int responseTimeout);
BackendResult sendRequest(int client_sc, const Frame& request, Frame& response);
BackendResult backendHello(int client_sc, uint64_t requestID);
BackendResult backendAuth(int client_sc, uint64_t requestID, const string& token);
BackendResult backendPing(int client_sc, uint64_t requestID);
BackendResult openReadyConnection(const string& serverAddress, int connectTimeout, int responseTimeout, const string& token, int& client_sc);
bool setBackendTimeout(int fd, int milliseconds);