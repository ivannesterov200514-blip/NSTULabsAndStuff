#pragma once
#include "codec.h"

Frame makeHelloRequest(uint64_t request_id);
Frame makeHelloResponse(uint64_t request_id);

Frame makePingRequest(uint64_t request_id);
Frame makePingResponse(uint64_t request_id);

Frame makeQuitRequest(uint64_t request_id);
Frame makeQuitResponse(uint64_t request_id);

Frame makeAuthRequest(uint64_t request_id, const string& token);
Frame makeAuthResponse(uint64_t request_id);

Frame makeCreateRequest(uint64_t request_id, const string& type, uint8_t priority, const string& payload);
Frame makeCreateResponse(uint64_t request_id, const string& task_id);

Frame makeGetRequest(uint64_t request_id, const string& task_id);
Frame makeGetResponse(uint64_t request_id, const WireTask& task);

Frame makeListRequest(uint64_t request_id, bool has_filter, uint8_t status);
Frame makeListResponse(uint64_t request_id, const vector<WireTask>& tasks);

Frame makeStartNextRequest(uint64_t request_id);
Frame makeStartNextResponse(uint64_t request_id, const WireTask& task);

Frame makeCompleteRequest(uint64_t request_id, const string& task_id);
Frame makeCompleteResponse(uint64_t request_id, const WireTask& task);

Frame makeFailRequest(uint64_t request_id, const string& task_id, const string& error);
Frame makeFailResponse(uint64_t request_id, const WireTask& task);

Frame makeCancelRequest(uint64_t request_id, const string& task_id);
Frame makeCancelResponse(uint64_t request_id, const WireTask& task);

Frame makeStatsRequest(uint64_t request_id);
Frame makeStatsResponse(
    uint64_t request_id,
    uint64_t total,
    uint64_t queued,
    uint64_t running,
    uint64_t completed,
    uint64_t failed,
    uint64_t cancelled,
    bool has_max_priority,
    uint8_t max_priority
);

Frame makeErrorResponse(uint64_t request_id, uint16_t command, uint16_t error_code, const string& message);