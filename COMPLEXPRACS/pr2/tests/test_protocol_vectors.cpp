#include <gtest/gtest.h>
#include "codec.h"
#include "commands.h"
#include <cctype>
#include <sstream>
#include <string>
#include <vector>

using namespace std;

static vector<uint8_t> expectedBytes(const string& hex) {
    vector<uint8_t> result;
    istringstream stream(hex);
    string byte;
    while (stream >> byte) {
        if (byte.size() != 2 || !isxdigit(static_cast<unsigned char>(byte[0])) || !isxdigit(static_cast<unsigned char>(byte[1]))) throw invalid_argument("Invalid reference byte");
        result.push_back(static_cast<uint8_t>(stoul(byte, nullptr, 16)));
    }
    return result;
}

TEST(ProtocolVectors, HelloAndAuthentication) {
    EXPECT_EQ(encodeFrame(makeHelloRequest(7)), expectedBytes("54 53 4B 31 01 01 00 01 00 00 00 00 00 00 00 07 00 00 00 01 01"));
    EXPECT_EQ(encodeFrame(makeAuthRequest(7, "abc")), expectedBytes("54 53 4B 31 01 01 00 02 00 00 00 00 00 00 00 07 00 00 00 05 00 03 61 62 63"));
    EXPECT_EQ(encodeFrame(makeHelloResponse(7)), expectedBytes("54 53 4B 31 01 02 00 01 00 00 00 00 00 00 00 07 00 00 00 01 01"));
}

TEST(ProtocolVectors, ControlCommands) {
    EXPECT_EQ(encodeFrame(makePingRequest(7)), expectedBytes("54 53 4B 31 01 01 00 03 00 00 00 00 00 00 00 07 00 00 00 00"));
    EXPECT_EQ(encodeFrame(makeQuitRequest(7)), expectedBytes("54 53 4B 31 01 01 00 04 00 00 00 00 00 00 00 07 00 00 00 00"));
    EXPECT_EQ(encodeFrame(makeStatsRequest(7)), expectedBytes("54 53 4B 31 01 01 01 08 00 00 00 00 00 00 00 07 00 00 00 00"));
}

TEST(ProtocolVectors, CreateAndGetRequests) {
    EXPECT_EQ(encodeFrame(makeCreateRequest(7, "email", 70, "send")), expectedBytes("54 53 4B 31 01 01 01 01 00 00 00 00 00 00 00 07 00 00 00 10 00 05 65 6D 61 69 6C 46 00 00 00 04 73 65 6E 64"));
    EXPECT_EQ(encodeFrame(makeGetRequest(7, "9")), expectedBytes("54 53 4B 31 01 01 01 02 00 00 00 00 00 00 00 07 00 00 00 03 00 01 39"));
}

TEST(ProtocolVectors, ListAndStartNextRequests) {
    EXPECT_EQ(encodeFrame(makeListRequest(7, false, 0)), expectedBytes("54 53 4B 31 01 01 01 03 00 00 00 00 00 00 00 07 00 00 00 01 00"));
    EXPECT_EQ(encodeFrame(makeListRequest(7, true, 2)), expectedBytes("54 53 4B 31 01 01 01 03 00 00 00 00 00 00 00 07 00 00 00 02 01 02"));
    EXPECT_EQ(encodeFrame(makeStartNextRequest(7)), expectedBytes("54 53 4B 31 01 01 01 04 00 00 00 00 00 00 00 07 00 00 00 00"));
}

TEST(ProtocolVectors, CompletionFailureAndCancellation) {
    EXPECT_EQ(encodeFrame(makeCompleteRequest(7, "9")), expectedBytes("54 53 4B 31 01 01 01 05 00 00 00 00 00 00 00 07 00 00 00 03 00 01 39"));
    EXPECT_EQ(encodeFrame(makeFailRequest(7, "9", "bad")), expectedBytes("54 53 4B 31 01 01 01 06 00 00 00 00 00 00 00 07 00 00 00 08 00 01 39 00 03 62 61 64"));
    EXPECT_EQ(encodeFrame(makeCancelRequest(7, "9")), expectedBytes("54 53 4B 31 01 01 01 07 00 00 00 00 00 00 00 07 00 00 00 03 00 01 39"));
}

TEST(ProtocolVectors, ExactTaskBytes) {
    WireTask task{"9", "email", "X", 70, 1, 1, 2, ""};
    vector<uint8_t> encoded;
    writeTask(encoded, task);
    EXPECT_EQ(encoded, expectedBytes("00 01 39 00 05 65 6D 61 69 6C 00 00 00 01 58 46 01 00 00 00 00 00 00 00 01 00 00 00 00 00 00 00 02 00 00"));
    size_t pos = 0;
    WireTask decoded = readTask(encoded, pos);
    EXPECT_EQ(pos, encoded.size());
    EXPECT_EQ(decoded.id, task.id);
    EXPECT_EQ(decoded.type, task.type);
    EXPECT_EQ(decoded.payload, task.payload);
    EXPECT_EQ(decoded.status, task.status);
    EXPECT_EQ(decoded.created_at, task.created_at);
    EXPECT_EQ(decoded.updated_at, task.updated_at);
}

TEST(ProtocolVectors, ErrorResponseExactBytes) {
    EXPECT_EQ(encodeFrame(makeErrorResponse(7, 0x0101, 9, "too big")), expectedBytes("54 53 4B 31 01 03 01 01 00 00 00 00 00 00 00 07 00 00 00 0B 00 09 00 07 74 6F 6F 20 62 69 67"));
}

TEST(ProtocolVectors, Utf8AndUnsignedBoundaries) {
    vector<uint8_t> encoded;
    writeShortString(encoded, "\xD0\x96");
    EXPECT_EQ(encoded, expectedBytes("00 02 D0 96"));
    encoded.clear();
    writeU16(encoded, 65535);
    writeU32(encoded, 0xffffffffu);
    writeU64(encoded, 0xffffffffffffffffULL);
    EXPECT_EQ(encoded, expectedBytes("FF FF FF FF FF FF FF FF FF FF FF FF FF FF"));
}
