
#include <iostream>
#include <sys/socket.h>
#include <netinet/in.h>
#include <unistd.h>
#include <vector>
#include <stdexcept>
#include "codec.h"
#include "commands.h"
#include "protocol.h"

using namespace std;

int recvExact(int client_sc, char* buffer, size_t needed) {
    size_t total = 0;

    while (total < needed) {
        ssize_t received = recv(client_sc, buffer + total, needed - total, 0);

        if (received == -1) {
            cerr << "Ошибка чтения" << endl;
            return -1;
        }

        if (received == 0) {
            if (total == 0) return 0;
            else return -1;
        }

        total += static_cast<size_t>(received);
    }

    return 1;
}

bool sendExact(int client_sc, const char* buffer, size_t needed) {
    size_t total = 0;

    while (total < needed) {
        ssize_t sent = send(client_sc, buffer + total, needed - total, 0);

        if (sent <= 0) {
            cerr << "Ошибка отправки" << endl;
            return false;
        }

        total += static_cast<size_t>(sent);
    }

    return true;
}

int main() {
    int server_sc = socket(AF_INET, SOCK_STREAM, 0);
    if (server_sc == -1) {
        cerr << "Socket creation failed" << endl;
        return 1;
    }
    cout << "Socket created successfully" << endl;

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(8080);
    address.sin_addr.s_addr = htonl(INADDR_ANY);

    if (bind(server_sc, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == -1) {
        cerr << "Bind failed" << endl;
        close(server_sc);
        return 1;
    }
    cout << "Bind successful" << endl;

    if (listen(server_sc, 5) == -1) {
        cerr << "Listen failed" << endl;
        close(server_sc);
        return 1;
    }
    cout << "Server is listening on port 8080" << endl;

    int client_sc = accept(server_sc, nullptr, nullptr);
    if (client_sc == -1) {
        cerr << "Accept failed" << endl;
        close(server_sc);
        return 1;
    }
    cout << "Client connected" << endl;

    try {
        char buffer[20];
        bool quitRequested = false;

        while (!quitRequested) {
            int result = recvExact(client_sc, buffer, sizeof(buffer));

            if (result == 0) {
                cout << "Client disconnected" << endl;
                break;
            }

            if (result == -1) {
                throw runtime_error("Failed to receive header");
            }

            vector<uint8_t> headerBytes(buffer, buffer + sizeof(buffer));
            FrameHeader header = decodeHeader(headerBytes);

            cout << "Version: " << static_cast<int>(header.version) << endl;
            cout << "Message type: " << static_cast<int>(header.message_type) << endl;
            cout << "Command: " << header.command << endl;
            cout << "Request ID: " << header.request_id << endl;
            cout << "Payload length: " << header.payload_length << endl;

            if (header.payload_length > 1024 * 1024) {
                throw runtime_error("Payload too large");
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

            if (frame.header.message_type != static_cast<uint8_t>(MessageType::Request)) {
                throw invalid_argument("Invalid message type");
            }

            switch (static_cast<Command>(frame.header.command)) {
                case Command::Hello: {
                    if (frame.payload.size() != 1 || frame.payload[0] != 1) {
                        throw invalid_argument("Invalid HELLO payload");
                    }

                    Frame response = makeHelloResponse(frame.header.request_id);
                    vector<uint8_t> res_bytes = encodeFrame(response);

                    if (!sendExact(client_sc,
                                   reinterpret_cast<const char*>(res_bytes.data()),
                                   res_bytes.size())) {
                        throw runtime_error("Failed to send response");
                    }

                    cout << "HELLO response sent" << endl;
                    break;
                }

                case Command::Ping: {
                    if (!frame.payload.empty()) {
                        throw invalid_argument("Invalid PING payload");
                    }

                    Frame response = makePingResponse(frame.header.request_id);
                    vector<uint8_t> res_bytes = encodeFrame(response);

                    if (!sendExact(client_sc,
                                   reinterpret_cast<const char*>(res_bytes.data()),
                                   res_bytes.size())) {
                        throw runtime_error("Failed to send response");
                    }

                    cout << "PING response sent" << endl;
                    break;
                }

                case Command::Quit: {
                    if (!frame.payload.empty()) {
                        throw invalid_argument("Invalid QUIT payload");
                    }

                    Frame response = makeQuitResponse(frame.header.request_id);
                    vector<uint8_t> res_bytes = encodeFrame(response);

                    if (!sendExact(client_sc,
                                   reinterpret_cast<const char*>(res_bytes.data()),
                                   res_bytes.size())) {
                        throw runtime_error("Failed to send response");
                    }

                    cout << "QUIT response sent" << endl;
                    quitRequested = true;
                    break;
                }

                default:
                    throw invalid_argument("Unknown command");
            }
        }
    }
    catch (const exception& e) {
        cerr << "Ошибка: " << e.what() << endl;
        close(client_sc);
        close(server_sc);
        return 1;
    }

    close(client_sc);
    close(server_sc);
    return 0;
}
