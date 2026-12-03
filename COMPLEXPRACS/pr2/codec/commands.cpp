#include "commands.h"

Frame makeHelloRequest(uint64_t request_id) {
    Frame frame;
    frame.header = {1, 1, 0x0001, request_id, 0};
    frame.payload.push_back(0x01);
    
    return frame;
}

Frame makeHelloResponse(uint64_t request_id) {
    Frame frame;
    frame.header = {1, 2, 0x0001, request_id, 0};
    frame.payload.push_back(0x01);

    return frame;
}

Frame makePingRequest(uint64_t request_id) {
    Frame frame;
    frame.header = {1, 1, 0x0003, request_id, 0};
    
    return frame;
}

Frame makePingResponse(uint64_t request_id) {
    Frame frame;
    frame.header = {1, 2, 0x0003, request_id, 0};
    
    return frame;
}

Frame makeQuitRequest(uint64_t request_id) {
    Frame frame;
    frame.header = {1, 1, 0x0004, request_id, 0};
    
    return frame;
}

Frame makeQuitResponse(uint64_t request_id) {
    Frame frame;
    frame.header = {1, 2, 0x0004, request_id, 0};
    
    return frame;
}

Frame makeAuthRequest(uint64_t request_id, const string& token) {
    Frame frame;
    frame.header = {1, 1, 0x0002, request_id, 0};
    writeShortString(frame.payload, token);

    return frame;
}

Frame makeAuthResponse(uint64_t request_id) {
    Frame frame;
    frame.header = {1, 2, 0x0002, request_id, 0};
    
    return frame;
}

Frame makeCreateRequest(uint64_t request_id, const string& type, uint8_t priority, const string& payload) {
    if (priority > 100) {
        throw invalid_argument("Некорректный приоритет");
    }
    
    Frame frame;
    frame.header = {1, 1, 0x0101, request_id, 0};
    writeShortString(frame.payload, type);
    writeU8(frame.payload, priority);
    writeLongString(frame.payload, payload);
    
    return frame;
}

Frame makeCreateResponse(uint64_t request_id, const string& task_id) {
    Frame frame;
    frame.header = {1, 2, 0x0101, request_id, 0};
    writeShortString(frame.payload, task_id);

    return frame;
}

Frame makeGetRequest(uint64_t request_id, const string& task_id) {
    Frame frame;
    frame.header = {1, 1, 0x0102, request_id, 0};
    writeShortString(frame.payload, task_id);

    return frame;
}

Frame makeGetResponse(uint64_t request_id, const WireTask& task) {
    Frame frame;
    frame.header = {1, 2, 0x0102, request_id, 0};
    writeTask(frame.payload, task);

    return frame;
}

Frame makeListRequest(uint64_t request_id, bool has_filter, uint8_t status) {
    if (has_filter && (status < 1 || status > 5)) {
        throw invalid_argument("Некорректный статус");
    }

    Frame frame;
    frame.header = {1, 1, 0x0103, request_id, 0};
    writeBool(frame.payload, has_filter);
    if (has_filter) {
        writeU8(frame.payload, status);
    }

    return frame;
}

Frame makeListResponse(uint64_t request_id, const vector<WireTask>& tasks) {
    Frame frame;
    frame.header = {1, 2, 0x0103, request_id, 0};
    writeU32(frame.payload, static_cast<uint32_t>(tasks.size()));
    for (const WireTask& task : tasks) {
        writeTask(frame.payload, task);
    }

    return frame;
}

Frame makeStartNextRequest(uint64_t request_id) {
    Frame frame;
    frame.header = {1, 1, 0x0104, request_id, 0};

    return frame;
}

Frame makeStartNextResponse(uint64_t request_id, const WireTask& task) {
    Frame frame;
    frame.header = {1, 2, 0x0104, request_id, 0};
    writeTask(frame.payload, task);

    return frame;
}

Frame makeCompleteRequest(uint64_t request_id, const string& task_id) {
    Frame frame;
    frame.header = {1, 1, 0x0105, request_id, 0};
    writeShortString(frame.payload, task_id);

    return frame;
}

Frame makeCompleteResponse(uint64_t request_id, const WireTask& task) {
    Frame frame;
    frame.header = {1, 2, 0x0105, request_id, 0};
    writeTask(frame.payload, task);

    return frame;
}

Frame makeFailRequest(uint64_t request_id, const string& task_id, const string& error) {
    Frame frame;
    frame.header = {1, 1, 0x0106, request_id, 0};
    writeShortString(frame.payload, task_id);
    writeShortString(frame.payload, error);

    return frame;
}

Frame makeFailResponse(uint64_t request_id, const WireTask& task) {
    Frame frame;
    frame.header = {1, 2, 0x0106, request_id, 0};
    writeTask(frame.payload, task);

    return frame;
}

Frame makeCancelRequest(uint64_t request_id, const string& task_id) {
    Frame frame;
    frame.header = {1, 1, 0x0107, request_id, 0};
    writeShortString(frame.payload, task_id);

    return frame;
}

Frame makeCancelResponse(uint64_t request_id, const WireTask& task) {
    Frame frame;
    frame.header = {1, 2, 0x0107, request_id, 0};
    writeTask(frame.payload, task);

    return frame;
}

Frame makeStatsRequest(uint64_t request_id) {
    Frame frame;
    frame.header = {1, 1, 0x0108, request_id, 0};

    return frame;
}

Frame makeStatsResponse(uint64_t request_id, uint64_t total, uint64_t queued, uint64_t running, uint64_t completed,
                        uint64_t failed, uint64_t cancelled, bool has_max_priority, uint8_t max_priority) {
    Frame frame;
    frame.header = {1, 2, 0x0108, request_id, 0};
    writeU64(frame.payload, total);
    writeU64(frame.payload, queued);
    writeU64(frame.payload, running);
    writeU64(frame.payload, completed);
    writeU64(frame.payload, failed);
    writeU64(frame.payload, cancelled);
    writeBool(frame.payload, has_max_priority);
    if (has_max_priority) {
        writeU8(frame.payload, max_priority);
    }
    
    writeU8(frame.payload, max_priority);

    return frame;
}

Frame makeErrorResponse(uint64_t request_id, uint16_t command, uint16_t error_code, const string& message) {
    Frame frame;
    frame.header = {1, 3, command, request_id, 0};
    writeU16(frame.payload, error_code);
    writeShortString(frame.payload, message);

    return frame;
}