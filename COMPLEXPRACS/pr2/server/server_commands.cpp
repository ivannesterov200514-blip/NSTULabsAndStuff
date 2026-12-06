#include "server_commands.h"
#include "server_network.h"
#include "server_utils.h"
#include "commands.h"
#include "protocol.h"
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace std;

void processCommand(int client_sc, const Frame& frame, TaskManager& manager, mutex& managerMutex, bool protectedMode, const unordered_set<string>& allowedTokens, ClientSession& session) {
    Command commandType = static_cast<Command>(frame.header.command);

    if (!session.helloDone && commandType != Command::Hello) {
        throw RequestError(ErrorCode::InvalidArguments, "HELLO must be the first command");
    }

    if (session.helloDone && commandType == Command::Hello) {
        throw RequestError(ErrorCode::InvalidArguments, "HELLO already completed");
    }

    if (session.helloDone && protectedMode && !session.authenticated && commandType != Command::Auth && commandType != Command::Ping && commandType != Command::Quit) {
        throw RequestError(ErrorCode::Unauthorized, "Authorization required");
    }

    switch (commandType) {
        case Command::Hello: {
            if (frame.payload.size() != 1 || frame.payload[0] != 1) {
                throw invalid_argument("Invalid HELLO payload");
            }

            Frame response = makeHelloResponse(frame.header.request_id);
            sendFrame(client_sc, response);

            session.helloDone = true;
            session.authenticated = !protectedMode;
            cout << "HELLO response sent" << endl;
            break;
        }

        case Command::Auth: {
            if (!protectedMode || session.authenticated) {
                throw RequestError(ErrorCode::InvalidArguments, "AUTH is not allowed in READY state");
            }

            size_t pos = 0;
            string token = readValidShortString(frame.payload, pos);

            if (pos != frame.payload.size()) {
                throw invalid_argument("Invalid AUTH payload");
            }

            if (allowedTokens.count(token) == 0) {
                session.failedAuthAttempts++;

                if (session.failedAuthAttempts >= 3) {
                    session.quitRequested = true;
                }

                throw RequestError(ErrorCode::InvalidToken, "Invalid token");
            }

            session.authenticated = true;
            Frame response = makeAuthResponse(frame.header.request_id);
            sendFrame(client_sc, response);

            cout << "AUTH response sent" << endl;
            break;
        }

        case Command::Ping: {
            if (!frame.payload.empty()) {
                throw invalid_argument("Invalid PING payload");
            }

            Frame response = makePingResponse(frame.header.request_id);
            sendFrame(client_sc, response);

            cout << "PING response sent" << endl;
            break;
        }

        case Command::Quit: {
            if (!frame.payload.empty()) {
                throw invalid_argument("Invalid QUIT payload");
            }

            Frame response = makeQuitResponse(frame.header.request_id);
            sendFrame(client_sc, response);

            cout << "QUIT response sent" << endl;
            session.quitRequested = true;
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
            sendFrame(client_sc, response);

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
            sendFrame(client_sc, response);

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
            if (response.payload.size() > 1024 * 1024) {
                throw RequestError(ErrorCode::MessageTooLarge, "Response too large");
            }

            sendFrame(client_sc, response);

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
            sendFrame(client_sc, response);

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
            sendFrame(client_sc, response);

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
            sendFrame(client_sc, response);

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
            sendFrame(client_sc, response);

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
            sendFrame(client_sc, response);

            cout << "STATS response sent" << endl;
            break;
        }

        default:
            throw RequestError(ErrorCode::UnknownCommand, "Unknown command");
    }
}