#pragma once
#include <string>
#include <chrono>
#include <atomic>
#include "codec.h"

using namespace std;

enum class BackendResult {
    Ok,
    Unavailable,
    Timeout,
    ProtocolError,
    PoolExhausted
};

// Момент времени, до которого должна завершиться операция
using BackendDeadline = chrono::steady_clock::time_point;

BackendResult sendRequest(int client_sc, const Frame& request, Frame& response, int readMs, int writeMs, BackendDeadline deadline = BackendDeadline::max(), const atomic<bool>* cancelled = nullptr);
BackendResult backendPing(int client_sc, uint64_t requestID, int readMs, int writeMs, BackendDeadline deadline = BackendDeadline::max(), const atomic<bool>* cancelled = nullptr);
BackendResult openReadyConnection(const string& serverAddress, int connectTimeout, int readTimeout, int writeTimeout, const string& token, int& client_sc, BackendDeadline deadline = BackendDeadline::max(), const atomic<bool>* cancelled = nullptr);