#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include "codec.h"
#include "server_utils.h"

int recvExact(int client_sc, char* buffer, size_t needed);
void sendFrame(int client_sc, const Frame& frame);
void sendFrame(int client_sc, const Frame& frame, uint32_t maxPayload);
void sendError(int client_sc, uint64_t requestId, uint16_t command, ErrorCode code, const string& message);
