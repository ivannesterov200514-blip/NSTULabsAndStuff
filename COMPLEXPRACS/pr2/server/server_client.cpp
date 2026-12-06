#include "server_client.h"
#include "server_commands.h"
#include "server_network.h"
#include "server_utils.h"
#include "protocol.h"
#include "server_log.h"
#include <iostream>
#include <sys/socket.h>
#include <unistd.h>
#include <vector>

using namespace std;

void handleClient(int client_sc, TaskManager& manager, mutex& managerMutex, const ServerConfig& config, const unordered_set<string>& allowedTokens, const atomic<bool>& stopping) {
    try {
        char buffer[20];
        ClientSession session;

        while (!session.quitRequested && !stopping.load()) {
            int result = recvExact(client_sc, buffer, sizeof(buffer));

            if (result == 0) {
                logMessage(LogLevel::Info, "Client disconnected");
                break;
            }

            if (result == -1) {
                throw runtime_error("Failed to receive header");
            }

            vector<uint8_t> headerBytes(buffer, buffer + sizeof(buffer));

            if (headerBytes[0] != 'T' || headerBytes[1] != 'S' || headerBytes[2] != 'K' || headerBytes[3] != '1') {
                throw runtime_error("Invalid frame magic");
            }

            size_t headerPos = 6;
            uint16_t command = readU16(headerBytes, headerPos);
            uint64_t requestId = readU64(headerBytes, headerPos);

            if (headerBytes[4] != 1) {
                sendError(client_sc, requestId, command, ErrorCode::UnsupportedVersion, "Unsupported protocol version");
                break;
            }

            if (headerBytes[5] != static_cast<uint8_t>(MessageType::Request)) {
                sendError(client_sc, requestId, command, ErrorCode::InvalidFrame, "Expected a request frame");
                break;
            }

            FrameHeader header = decodeHeader(headerBytes);

            logMessage(LogLevel::Debug, "Version: " + to_string(header.version));
            logMessage(LogLevel::Debug, "Message type: " + to_string(header.message_type));
            logMessage(LogLevel::Debug, "Command: " + to_string(header.command));
            logMessage(LogLevel::Debug, "Request ID: " + to_string(header.request_id));
            logMessage(LogLevel::Debug, "Payload length: " + to_string(header.payload_length));

            if (header.payload_length > config.maxPayload) {
                sendError(client_sc, header.request_id, header.command, ErrorCode::MessageTooLarge, "Payload too large");
                break;
            }

            vector<char> payload(header.payload_length);

            if (header.payload_length > 0) {
                if (recvExact(client_sc, payload.data(), payload.size()) != 1) {
                    throw runtime_error("Failed to receive payload");
                }
            }

            logMessage(LogLevel::Debug, "Payload received: " + to_string(payload.size()) + " bytes");

            vector<uint8_t> fullBytes = headerBytes;
            fullBytes.insert(fullBytes.end(), payload.begin(), payload.end());
            Frame frame = decodeFrame(fullBytes);

            logMessage(LogLevel::Debug, "Frame decoded successfully");
            logMessage(LogLevel::Debug, "Command: " + to_string(frame.header.command));
            logMessage(LogLevel::Debug, "Payload size: " + to_string(frame.payload.size()));

            if (stopping.load()) break;

            try {
                processCommand(client_sc, frame, manager, managerMutex, config.protectedMode, allowedTokens, session, config.maxPayload, config.stateFile);
            }
            catch (const RequestError& e) {
                logMessage(LogLevel::Info, "Request error");
                sendError(client_sc, frame.header.request_id, frame.header.command, e.code, e.what());
            }
            catch (const invalid_argument& e) {
                logMessage(LogLevel::Info, "Invalid arguments");
                sendError(client_sc, frame.header.request_id, frame.header.command, ErrorCode::InvalidArguments, "Invalid request arguments");
            }
            catch (const out_of_range& e) {
                logMessage(LogLevel::Info, "Invalid arguments");
                sendError(client_sc, frame.header.request_id, frame.header.command, ErrorCode::InvalidArguments, "Invalid request arguments");
            }
            catch (const logic_error& e) {
                logMessage(LogLevel::Info, "Invalid transition");
                sendError(client_sc, frame.header.request_id, frame.header.command, ErrorCode::InvalidTransition, "Invalid task state transition");
            }
            catch (const exception& e) {
                logMessage(LogLevel::Error, "Internal server error");
                sendError(client_sc, frame.header.request_id, frame.header.command, ErrorCode::InternalError, "Internal server error");
            }
        }
    }
    catch (const exception& e) {
        logMessage(LogLevel::Error, "Client connection error");
    }

}
