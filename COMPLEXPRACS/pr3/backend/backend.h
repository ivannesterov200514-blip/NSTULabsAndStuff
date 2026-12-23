#pragma once
#include <string>
#include "codec.h"

enum class BackendResult {
    Ok,
    Unavailable,
    Timeout,
    ProtocolError
};

int openBackendConnection(const std::string& serverAddress, int connectTimeout, int responseTimeout);
BackendResult sendRequest(int client_sc, const Frame& request, Frame& response);