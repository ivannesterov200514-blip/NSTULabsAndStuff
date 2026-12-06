#include "server_client.h"
#include "server_commands.h"
#include "server_network.h"
#include "server_utils.h"
#include "protocol.h"
#include <iostream>
#include <sys/socket.h>
#include <unistd.h>
#include <vector>

using namespace std;

void handleClient(int client_sc, TaskManager& manager, mutex& managerMutex, bool protectedMode, const unordered_set<string>& allowedTokens) {
    try {
        char buffer[20];
        ClientSession session;

        while (!session.quitRequested) {
            int result = recvExact(client_sc, buffer, sizeof(buffer));

            if (result == 0) {
                cout << "Client disconnected" << endl;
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

            cout << "Version: " << static_cast<int>(header.version) << endl;
            cout << "Message type: " << static_cast<int>(header.message_type) << endl;
            cout << "Command: " << header.command << endl;
            cout << "Request ID: " << header.request_id << endl;
            cout << "Payload length: " << header.payload_length << endl;

            if (header.payload_length > 1024 * 1024) {
                sendError(client_sc, header.request_id, header.command, ErrorCode::MessageTooLarge, "Payload too large");
                break;
            }

            vector<char> payload(header.payload_length);

            if (header.payload_length > 0) {
                if (recvExact(client_sc, payload.data(), payload.size()) != 1) {
                    throw runtime_error("Failed to receive payload");
                }
            }

            cout << "Payload received: " << payload.size() << " bytes" << endl;

            vector<uint8_t> fullBytes = headerBytes;
            fullBytes.insert(fullBytes.end(), payload.begin(), payload.end());
            Frame frame = decodeFrame(fullBytes);

            cout << "Frame decoded successfully" << endl;
            cout << "Command: " << frame.header.command << endl;
            cout << "Payload size: " << frame.payload.size() << endl;

            try {
                processCommand(client_sc, frame, manager, managerMutex, protectedMode, allowedTokens, session);
            }
            catch (const RequestError& e) {
                cerr << "Request error: " << e.what() << endl;
                sendError(client_sc, frame.header.request_id, frame.header.command, e.code, e.what());
            }
            catch (const invalid_argument& e) {
                cerr << "Invalid arguments: " << e.what() << endl;
                sendError(client_sc, frame.header.request_id, frame.header.command, ErrorCode::InvalidArguments, "Invalid request arguments");
            }
            catch (const out_of_range& e) {
                cerr << "Invalid arguments: " << e.what() << endl;
                sendError(client_sc, frame.header.request_id, frame.header.command, ErrorCode::InvalidArguments, "Invalid request arguments");
            }
            catch (const logic_error& e) {
                cerr << "Invalid transition: " << e.what() << endl;
                sendError(client_sc, frame.header.request_id, frame.header.command, ErrorCode::InvalidTransition, "Invalid task state transition");
            }
            catch (const exception& e) {
                cerr << "Internal server error: " << e.what() << endl;
                sendError(client_sc, frame.header.request_id, frame.header.command, ErrorCode::InternalError, "Internal server error");
            }
        }
    }
    catch (const exception& e) {
        cerr << "Ошибка: " << e.what() << endl;
    }

    close(client_sc);
    cout << "Client connection closed" << endl;
}
