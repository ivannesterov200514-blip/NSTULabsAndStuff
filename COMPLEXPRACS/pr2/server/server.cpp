#include <iostream>
#include <sys/socket.h>
#include <netinet/in.h>
#include <unistd.h>
#include <vector>
#include <string>
#include <stdexcept>
#include <thread>
#include <mutex>
#include <functional>
#include <sstream>
#include <iomanip>
#include <ctime>
#include <fstream>
#include <unordered_set>
#include "taskmanager.h"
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
        ssize_t sent = send(client_sc, buffer + total, needed - total, MSG_NOSIGNAL);

        if (sent <= 0) {
            cerr << "Failed to send" << endl;
            return false;
        }

        total += static_cast<size_t>(sent);
    }

    return true;
}

enum class ErrorCode : uint16_t {
    InvalidFrame = 1,
    UnsupportedVersion = 2,
    UnknownCommand = 3,
    Unauthorized = 4,
    InvalidToken = 5,
    NotFound = 6,
    InvalidTransition = 7,
    QueueEmpty = 8,
    MessageTooLarge = 9,
    InvalidUtf8 = 10,
    InvalidArguments = 11,
    InternalError = 12
};

class RequestError : public runtime_error {
public:
    ErrorCode code;

    RequestError(ErrorCode errorCode, const string& message) : runtime_error(message), code(errorCode) {}
};

void sendError(int client_sc, uint64_t requestId, uint16_t command, ErrorCode code, const string& message) {
    Frame response = makeErrorResponse(requestId, command, static_cast<uint16_t>(code), message);
    vector<uint8_t> res_bytes = encodeFrame(response);

    if (!sendExact(client_sc, reinterpret_cast<const char*>(res_bytes.data()), res_bytes.size())) {
        throw runtime_error("Failed to send error response");
    }
}

bool isValidUtf8(const string& value) {
    for (size_t i = 0; i < value.size();) {
        uint8_t first = static_cast<uint8_t>(value[i]);

        if (first < 0x80) {
            i++;
            continue;
        }

        size_t length;
        uint32_t codePoint;
        uint32_t minimum;

        if ((first & 0xE0) == 0xC0) {
            length = 2;
            codePoint = first & 0x1F;
            minimum = 0x80;
        }
        else if ((first & 0xF0) == 0xE0) {
            length = 3;
            codePoint = first & 0x0F;
            minimum = 0x800;
        }
        else if ((first & 0xF8) == 0xF0) {
            length = 4;
            codePoint = first & 0x07;
            minimum = 0x10000;
        }
        else {
            return false;
        }

        if (length > value.size() - i) return false;

        for (size_t j = 1; j < length; j++) {
            uint8_t next = static_cast<uint8_t>(value[i + j]);

            if ((next & 0xC0) != 0x80) return false;
            codePoint = (codePoint << 6) | (next & 0x3F);
        }

        if (codePoint < minimum || codePoint > 0x10FFFF) return false;
        if (codePoint >= 0xD800 && codePoint <= 0xDFFF) return false;

        i += length;
    }

    return true;
}

string readValidShortString(const vector<uint8_t>& payload, size_t& pos) {
    string value = readShortString(payload, pos);

    if (!isValidUtf8(value)) {
        throw RequestError(ErrorCode::InvalidUtf8, "Invalid UTF-8 string");
    }

    return value;
}

string readValidLongString(const vector<uint8_t>& payload, size_t& pos) {
    string value = readLongString(payload, pos);

    if (!isValidUtf8(value)) {
        throw RequestError(ErrorCode::InvalidUtf8, "Invalid UTF-8 string");
    }

    return value;
}

uint64_t parseTimestamp(const string& date) {
    tm timeInfo{};
    timeInfo.tm_isdst = -1;
    istringstream stream(date);
    stream >> get_time(&timeInfo, "%Y-%m-%d %H:%M:%S");

    if (stream.fail()) {
        throw invalid_argument("Invalid date format");
    }

    time_t timestamp = mktime(&timeInfo);

    if (timestamp == static_cast<time_t>(-1)) {
        throw invalid_argument("Invalid timestamp");
    }

    return static_cast<uint64_t>(timestamp) * 1000;
}

uint64_t parseTaskId(const string& value) {
    if (value.empty()) {
        throw invalid_argument("Invalid task ID");
    }

    for (char c : value) {
        if (c < '0' || c > '9') {
            throw invalid_argument("Invalid task ID");
        }
    }

    return stoull(value);
}

string statusToString(uint8_t status) {
    switch (status) {
        case 1: return "queued";
        case 2: return "running";
        case 3: return "completed";
        case 4: return "failed";
        case 5: return "cancelled";
        default: throw invalid_argument("Invalid task status");
    }
}

WireTask toWireTask(const Task& task) {
    WireTask wireTask{};
    wireTask.id = to_string(task.id);
    wireTask.type = task.type;
    wireTask.payload = task.payload;
    wireTask.priority = static_cast<uint8_t>(task.priority);
    wireTask.error = task.error;

    if (task.status == "queued") {
        wireTask.status = 1;
    }
    else if (task.status == "running") {
        wireTask.status = 2;
    }
    else if (task.status == "completed") {
        wireTask.status = 3;
    }
    else if (task.status == "failed") {
        wireTask.status = 4;
    }
    else if (task.status == "cancelled") {
        wireTask.status = 5;
    }
    else {
        throw invalid_argument("Unknown task status");
    }

    wireTask.created_at = parseTimestamp(task.created_at);
    wireTask.updated_at = parseTimestamp(task.updated_at);

    return wireTask;
}

void handleClient(int client_sc, TaskManager& manager, mutex& managerMutex, bool protectedMode, const unordered_set<string>& allowedTokens) {
    try {
        char buffer[20];
        bool quitRequested = false;
        bool helloDone = false;
        bool authenticated = false;
        int failedAuthAttempts = 0;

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
                Command commandType = static_cast<Command>(frame.header.command);

                if (!helloDone && commandType != Command::Hello) {
                    throw RequestError(ErrorCode::InvalidArguments, "HELLO must be the first command");
                }

                if (helloDone && commandType == Command::Hello) {
                    throw RequestError(ErrorCode::InvalidArguments, "HELLO already completed");
                }

                if (helloDone && protectedMode && !authenticated && commandType != Command::Auth && commandType != Command::Ping && commandType != Command::Quit) {
                    throw RequestError(ErrorCode::Unauthorized, "Authorization required");
                }

                switch (commandType) {
                    case Command::Hello: {
                        if (frame.payload.size() != 1 || frame.payload[0] != 1) {
                            throw invalid_argument("Invalid HELLO payload");
                        }

                        Frame response = makeHelloResponse(frame.header.request_id);
                        vector<uint8_t> res_bytes = encodeFrame(response);

                        if (!sendExact(client_sc, reinterpret_cast<const char*>(res_bytes.data()), res_bytes.size())) {
                            throw runtime_error("Failed to send response");
                        }

                        helloDone = true;
                        authenticated = !protectedMode;
                        cout << "HELLO response sent" << endl;
                        break;
                    }

                    case Command::Auth: {
                        if (!protectedMode || authenticated) {
                            throw RequestError(ErrorCode::InvalidArguments, "AUTH is not allowed in READY state");
                        }

                        size_t pos = 0;
                        string token = readValidShortString(frame.payload, pos);

                        if (pos != frame.payload.size()) {
                            throw invalid_argument("Invalid AUTH payload");
                        }

                        if (allowedTokens.count(token) == 0) {
                            failedAuthAttempts++;

                            if (failedAuthAttempts >= 3) {
                                quitRequested = true;
                            }

                            throw RequestError(ErrorCode::InvalidToken, "Invalid token");
                        }

                        authenticated = true;
                        Frame response = makeAuthResponse(frame.header.request_id);
                        vector<uint8_t> res_bytes = encodeFrame(response);

                        if (!sendExact(client_sc, reinterpret_cast<const char*>(res_bytes.data()), res_bytes.size())) {
                            throw runtime_error("Failed to send response");
                        }

                        cout << "AUTH response sent" << endl;
                        break;
                    }

                    case Command::Ping: {
                        if (!frame.payload.empty()) {
                            throw invalid_argument("Invalid PING payload");
                        }

                        Frame response = makePingResponse(frame.header.request_id);
                        vector<uint8_t> res_bytes = encodeFrame(response);

                        if (!sendExact(client_sc, reinterpret_cast<const char*>(res_bytes.data()), res_bytes.size())) {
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

                        if (!sendExact(client_sc, reinterpret_cast<const char*>(res_bytes.data()), res_bytes.size())) {
                            throw runtime_error("Failed to send response");
                        }

                        cout << "QUIT response sent" << endl;
                        quitRequested = true;
                        break;
                    }

                    case Command::Create: {
                        size_t pos = 0;
                        string type = readValidShortString(frame.payload, pos);
                        uint8_t priority = readU8(frame.payload, pos);
                        string taskPayload = readValidLongString(frame.payload, pos);

                        if (pos != frame.payload.size()) {
                            throw invalid_argument("Invalid CREATE payload");
                        }

                        cout << "Type: " << type << endl;
                        cout << "Priority: " << static_cast<int>(priority) << endl;
                        cout << "Task payload: " << taskPayload << endl;

                        uint64_t taskId;

                        {
                            lock_guard<mutex> lock(managerMutex);
                            taskId = manager.createTask(type, taskPayload, priority);
                        }

                        Frame response = makeCreateResponse(frame.header.request_id, to_string(taskId));
                        vector<uint8_t> res_bytes = encodeFrame(response);

                        if (!sendExact(client_sc, reinterpret_cast<const char*>(res_bytes.data()), res_bytes.size())) {
                            throw runtime_error("Failed to send response");
                        }

                        cout << "CREATE response sent. Task ID: " << taskId << endl;
                        break;
                    }

                    case Command::Get: {
                        size_t pos = 0;
                        string taskIdString = readValidShortString(frame.payload, pos);

                        if (pos != frame.payload.size()) {
                            throw invalid_argument("Invalid GET payload");
                        }

                        uint64_t taskId = parseTaskId(taskIdString);
                        cout << "GET task ID: " << taskId << endl;

                        Task task;

                        {
                            lock_guard<mutex> lock(managerMutex);
                            try {
                                task = *manager.getTask(taskId);
                            }
                            catch (const out_of_range&) {
                                throw RequestError(ErrorCode::NotFound, "Task not found");
                            }
                        }

                        cout << "Task ID: " << task.id << endl;
                        cout << "Type: " << task.type << endl;
                        cout << "Priority: " << task.priority << endl;
                        cout << "Status: " << task.status << endl;
                        cout << "Payload: " << task.payload << endl;

                        WireTask wireTask = toWireTask(task);
                        Frame response = makeGetResponse(frame.header.request_id, wireTask);
                        vector<uint8_t> res_bytes = encodeFrame(response);

                        if (!sendExact(client_sc, reinterpret_cast<const char*>(res_bytes.data()), res_bytes.size())) {
                            throw runtime_error("Failed to send response");
                        }

                        cout << "GET response sent" << endl;
                        break;
                    }

                    case Command::List: {
                        size_t pos = 0;
                        bool hasFilter = readBool(frame.payload, pos);
                        string filter;

                        if (hasFilter) {
                            uint8_t status = readU8(frame.payload, pos);
                            filter = statusToString(status);
                        }

                        if (pos != frame.payload.size()) {
                            throw invalid_argument("Invalid LIST payload");
                        }

                        vector<Task> tasks;

                        {
                            lock_guard<mutex> lock(managerMutex);
                            Arr result;
                            manager.listTasks(result, filter);

                            for (int i = 0; i < result.arr_getsz(); i++) {
                                tasks.push_back(*result.arr_search(i));
                            }
                        }

                        vector<WireTask> wireTasks;

                        for (const Task& task : tasks) {
                            wireTasks.push_back(toWireTask(task));
                        }

                        Frame response = makeListResponse(frame.header.request_id, wireTasks);
                        vector<uint8_t> res_bytes = encodeFrame(response);

                        if (response.payload.size() > 1024 * 1024) {
                            throw RequestError(ErrorCode::MessageTooLarge, "Response too large");
                        }

                        if (!sendExact(client_sc, reinterpret_cast<const char*>(res_bytes.data()), res_bytes.size())) {
                            throw runtime_error("Failed to send response");
                        }

                        cout << "LIST response sent. Tasks: " << tasks.size() << endl;
                        break;
                    }

                    case Command::StartNext: {
                        if (!frame.payload.empty()) {
                            throw invalid_argument("Invalid START_NEXT payload");
                        }

                        Task task;

                        {
                            lock_guard<mutex> lock(managerMutex);
                            try {
                                task = *manager.startNextTask();
                            }
                            catch (const out_of_range&) {
                                throw RequestError(ErrorCode::QueueEmpty, "Task queue is empty");
                            }
                        }

                        WireTask wireTask = toWireTask(task);
                        Frame response = makeStartNextResponse(frame.header.request_id, wireTask);
                        vector<uint8_t> res_bytes = encodeFrame(response);

                        if (!sendExact(client_sc, reinterpret_cast<const char*>(res_bytes.data()), res_bytes.size())) {
                            throw runtime_error("Failed to send response");
                        }

                        cout << "START_NEXT response sent. Task ID: " << task.id << endl;
                        break;
                    }

                    case Command::Complete: {
                        size_t pos = 0;
                        string taskIdString = readValidShortString(frame.payload, pos);

                        if (pos != frame.payload.size()) {
                            throw invalid_argument("Invalid COMPLETE payload");
                        }

                        uint64_t taskId = parseTaskId(taskIdString);
                        Task task;

                        {
                            lock_guard<mutex> lock(managerMutex);
                            try {
                                manager.completeTask(taskId);
                                task = *manager.getTask(taskId);
                            }
                            catch (const out_of_range&) {
                                throw RequestError(ErrorCode::NotFound, "Task not found");
                            }
                        }

                        WireTask wireTask = toWireTask(task);
                        Frame response = makeCompleteResponse(frame.header.request_id, wireTask);
                        vector<uint8_t> res_bytes = encodeFrame(response);

                        if (!sendExact(client_sc, reinterpret_cast<const char*>(res_bytes.data()), res_bytes.size())) {
                            throw runtime_error("Failed to send response");
                        }

                        cout << "COMPLETE response sent. Task ID: " << taskId << endl;
                        break;
                    }

                    case Command::Fail: {
                        size_t pos = 0;
                        string taskIdString = readValidShortString(frame.payload, pos);
                        string error = readValidShortString(frame.payload, pos);

                        if (pos != frame.payload.size()) {
                            throw invalid_argument("Invalid FAIL payload");
                        }

                        uint64_t taskId = parseTaskId(taskIdString);
                        Task task;

                        {
                            lock_guard<mutex> lock(managerMutex);
                            try {
                                manager.failTask(taskId, error);
                                task = *manager.getTask(taskId);
                            }
                            catch (const out_of_range&) {
                                throw RequestError(ErrorCode::NotFound, "Task not found");
                            }
                        }

                        WireTask wireTask = toWireTask(task);
                        Frame response = makeFailResponse(frame.header.request_id, wireTask);
                        vector<uint8_t> res_bytes = encodeFrame(response);

                        if (!sendExact(client_sc, reinterpret_cast<const char*>(res_bytes.data()), res_bytes.size())) {
                            throw runtime_error("Failed to send response");
                        }

                        cout << "FAIL response sent. Task ID: " << taskId << endl;
                        break;
                    }

                    case Command::Cancel: {
                        size_t pos = 0;
                        string taskIdString = readValidShortString(frame.payload, pos);

                        if (pos != frame.payload.size()) {
                            throw invalid_argument("Invalid CANCEL payload");
                        }

                        uint64_t taskId = parseTaskId(taskIdString);
                        Task task;

                        {
                            lock_guard<mutex> lock(managerMutex);
                            try {
                                manager.cancelTask(taskId);
                                task = *manager.getTask(taskId);
                            }
                            catch (const out_of_range&) {
                                throw RequestError(ErrorCode::NotFound, "Task not found");
                            }
                        }

                        WireTask wireTask = toWireTask(task);
                        Frame response = makeCancelResponse(frame.header.request_id, wireTask);
                        vector<uint8_t> res_bytes = encodeFrame(response);

                        if (!sendExact(client_sc, reinterpret_cast<const char*>(res_bytes.data()), res_bytes.size())) {
                            throw runtime_error("Failed to send response");
                        }

                        cout << "CANCEL response sent. Task ID: " << taskId << endl;
                        break;
                    }

                    case Command::Stats: {
                        if (!frame.payload.empty()) {
                            throw invalid_argument("Invalid STATS payload");
                        }

                        TaskStats stats;

                        {
                            lock_guard<mutex> lock(managerMutex);
                            stats = manager.getStats();
                        }

                        bool hasMaxPriority = stats.max_priority >= 0;
                        uint8_t maxPriority = hasMaxPriority ? static_cast<uint8_t>(stats.max_priority) : 0;

                        Frame response = makeStatsResponse(frame.header.request_id, stats.total, stats.queued, stats.running, stats.completed, stats.failed, stats.cancelled, hasMaxPriority, maxPriority);
                        vector<uint8_t> res_bytes = encodeFrame(response);

                        if (!sendExact(client_sc, reinterpret_cast<const char*>(res_bytes.data()), res_bytes.size())) {
                            throw runtime_error("Failed to send response");
                        }

                        cout << "STATS response sent" << endl;
                        break;
                    }

                    default:
                        throw RequestError(ErrorCode::UnknownCommand, "Unknown command");
                }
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

int main(int argc, char* argv[]) {
    bool protectedMode = false;
    unordered_set<string> allowedTokens;

    if (argc == 3 && string(argv[1]) == "--protected") {
        protectedMode = true;
        ifstream tokenFile(argv[2]);

        if (!tokenFile.is_open()) {
            cerr << "Failed to open token file" << endl;
            return 1;
        }

        string token;

        while (getline(tokenFile, token)) {
            if (!token.empty() && token.back() == '\r') token.pop_back();
            if (token.empty() || token[0] == '#') continue;

            if (token.size() > 65535 || !isValidUtf8(token)) {
                cerr << "Invalid token file" << endl;
                return 1;
            }

            allowedTokens.insert(token);
        }

        if (allowedTokens.empty()) {
            cerr << "Token file is empty" << endl;
            return 1;
        }
    }
    else if (argc != 1 && !(argc == 2 && string(argv[1]) == "--open")) {
        cerr << "Usage: ./server_app [--open | --protected tokens.txt]" << endl;
        return 1;
    }

    int server_sc = socket(AF_INET, SOCK_STREAM, 0);

    if (server_sc == -1) {
        cerr << "Socket creation failed" << endl;
        return 1;
    }

    cout << "Socket created successfully" << endl;

    int reuse = 1;

    if (setsockopt(server_sc, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) == -1) {
        cerr << "Failed to set socket options" << endl;
        close(server_sc);
        return 1;
    }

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

    TaskManager manager;
    mutex managerMutex;

    while (true) {
        int client_sc = accept(server_sc, nullptr, nullptr);

        if (client_sc == -1) {
            cerr << "Accept failed" << endl;
            close(server_sc);
            return 1;
        }

        cout << "Client connected" << endl;

        thread clientThread(handleClient, client_sc, ref(manager), ref(managerMutex), protectedMode, cref(allowedTokens));
        clientThread.detach();
    }

    close(server_sc);
    return 0;
}
