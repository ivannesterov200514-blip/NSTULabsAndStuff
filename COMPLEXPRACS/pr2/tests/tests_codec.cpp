#include <gtest/gtest.h>
#include <cstdint>
#include <vector>
#include <stdexcept>
#include <string>
#include "codec.h"
#include "commands.h"

using namespace std;

TEST(CodecTest, EncodeHeader) {
    FrameHeader header{1, 1, 1, 1, 1};
    vector<uint8_t> bytes = encodeHeader(header);
    vector<uint8_t> expected = {
        0x54, 0x53, 0x4B, 0x31,
        0x01, 0x01,
        0x00, 0x01,
        0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x01,
        0x00, 0x00, 0x00, 0x01
    };

    EXPECT_EQ(bytes, expected);
}

TEST(CodecTest, DecodeHeader) {
    vector<uint8_t> bytes = {
        0x54, 0x53, 0x4B, 0x31,
        0x01, 0x01,
        0x00, 0x01,
        0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x01,
        0x00, 0x00, 0x00, 0x01
    };
    FrameHeader header = decodeHeader(bytes);
    FrameHeader expected{1, 1, 1, 1, 1};

    EXPECT_EQ(header.version, expected.version);
    EXPECT_EQ(header.message_type, expected.message_type);
    EXPECT_EQ(header.command, expected.command);
    EXPECT_EQ(header.request_id, expected.request_id);
    EXPECT_EQ(header.payload_length, expected.payload_length);
}

TEST(CodecTest, InvalidMagic) {
    vector<uint8_t> bytes(20, 0);
    bytes[0] = 'T';
    bytes[1] = 'S';
    bytes[2] = 'K';
    bytes[3] = '2';

    EXPECT_THROW(decodeHeader(bytes), invalid_argument);
}

TEST(CodecTest, ShortHeader) {
    vector<uint8_t> bytes(10, 0);

    EXPECT_THROW(decodeHeader(bytes), out_of_range);
}


TEST(CodecTest, WriteU16) {
    vector<uint8_t> buffer;
    writeU16(buffer, 0x1234);
    vector<uint8_t> expected = {0x12, 0x34};

    EXPECT_EQ(buffer, expected);
}

TEST(CodecTest, WriteU32) {
    vector<uint8_t> buffer;
    writeU32(buffer, 0x12345678);
    vector<uint8_t> expected = { 0x12, 0x34, 0x56, 0x78 };

    EXPECT_EQ(buffer, expected);
}

TEST(CodecTest, WriteU64) {
    vector<uint8_t> buffer;
    writeU64(buffer, 0x0102030405060708ULL);
    vector<uint8_t> expected = { 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08 };

    EXPECT_EQ(buffer, expected);
}

TEST(CodecTest, ReadU16) {
    vector<uint8_t> buffer = {0x12, 0x34};
    size_t pos = 0;

    uint16_t result = readU16(buffer, pos);

    EXPECT_EQ(result, 0x1234);
    EXPECT_EQ(pos, 2);
}

TEST(CodecTest, ReadU32) {
    vector<uint8_t> buffer = {
        0x12, 0x34, 0x56, 0x78
    };
    size_t pos = 0;

    uint32_t result = readU32(buffer, pos);

    EXPECT_EQ(result, 0x12345678);
    EXPECT_EQ(pos, 4);
}

TEST(CodecTest, ReadU64) {
    vector<uint8_t> buffer = {
        0x01, 0x02, 0x03, 0x04,
        0x05, 0x06, 0x07, 0x08
    };
    size_t pos = 0;

    uint64_t result = readU64(buffer, pos);

    EXPECT_EQ(result, 0x0102030405060708ULL);
    EXPECT_EQ(pos, 8);
}

TEST(CodecTest, ReadShortBuffer) {
    vector<uint8_t> buffer = {0x01};
    size_t pos = 0;

    EXPECT_THROW(readU16(buffer, pos), out_of_range);
    EXPECT_THROW(readU32(buffer, pos), out_of_range);
    EXPECT_THROW(readU64(buffer, pos), out_of_range);

    EXPECT_EQ(pos, 0);
}

TEST(CodecTest, ReadInvalidPosition) {
    vector<uint8_t> buffer = {0x01, 0x02};
    size_t pos = 5;

    EXPECT_THROW(readU16(buffer, pos), out_of_range);
    EXPECT_THROW(readU32(buffer, pos), out_of_range);
    EXPECT_THROW(readU64(buffer, pos), out_of_range);
}


TEST(CodecTest, EncodeFrame) {
    Frame frame;
    frame.header = {1, 1, 1, 7, 0};
    frame.payload = {0x01};

    vector<uint8_t> bytes = encodeFrame(frame);

    vector<uint8_t> expected = {
        0x54, 0x53, 0x4B, 0x31,
        0x01, 0x01,
        0x00, 0x01,
        0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x07,
        0x00, 0x00, 0x00, 0x01,
        0x01
    };

    EXPECT_EQ(bytes, expected);
}

TEST(CodecTest, DecodeFrame) {
    vector<uint8_t> bytes = {
        0x54, 0x53, 0x4B, 0x31,
        0x01, 0x01,
        0x00, 0x01,
        0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x07,
        0x00, 0x00, 0x00, 0x01,
        0x01
    };

    Frame frame = decodeFrame(bytes);

    EXPECT_EQ(frame.header.version, 1);
    EXPECT_EQ(frame.header.message_type, 1);
    EXPECT_EQ(frame.header.command, 1);
    EXPECT_EQ(frame.header.request_id, 7);
    EXPECT_EQ(frame.header.payload_length, 1);

    vector<uint8_t> expected = {0x01};

    EXPECT_EQ(frame.payload, expected);
}

TEST(CodecTest, EmptyPayload) {
    Frame frame;
    frame.header = {1, 1, 3, 10, 0};
    frame.payload = {};

    vector<uint8_t> bytes = encodeFrame(frame);

    EXPECT_EQ(bytes.size(), 20);

    Frame decoded = decodeFrame(bytes);

    EXPECT_EQ(decoded.header.command, 3);
    EXPECT_EQ(decoded.header.request_id, 10);
    EXPECT_EQ(decoded.header.payload_length, 0);
    EXPECT_TRUE(decoded.payload.empty());
}

TEST(CodecTest, InvalidPayloadLength) {
    vector<uint8_t> bytes = {
        0x54, 0x53, 0x4B, 0x31,
        0x01, 0x01,
        0x00, 0x01,
        0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x01,
        0x00, 0x00, 0x00, 0x03,
        0x01, 0x02
    };

    EXPECT_THROW(decodeFrame(bytes), invalid_argument);
}

TEST(CodecTest, ExtraPayloadByte) {
    vector<uint8_t> bytes = {
        0x54, 0x53, 0x4B, 0x31,
        0x01, 0x01,
        0x00, 0x01,
        0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x01,
        0x00, 0x00, 0x00, 0x01,
        0x01, 0x02
    };

    EXPECT_THROW(decodeFrame(bytes), invalid_argument);
}

TEST(CodecTest, WriteBool) {
    vector<uint8_t> buffer;
    writeBool(buffer, true);
    writeBool(buffer, false);
    vector<uint8_t> expected = {0x01, 0x00};

    EXPECT_EQ(buffer, expected);
}

TEST(CodecTest, ReadBool) {
    vector<uint8_t> buffer = {0x01, 0x00};
    size_t pos = 0;

    EXPECT_TRUE(readBool(buffer, pos));
    EXPECT_FALSE(readBool(buffer, pos));
    EXPECT_EQ(pos, 2);
}

TEST(CodecTest, InvalidBool) {
    vector<uint8_t> buffer = {0x02};
    size_t pos = 0;

    EXPECT_THROW(readBool(buffer, pos), invalid_argument);
}

TEST(CodecTest, ReadBoolShortBuffer) {
    vector<uint8_t> buffer;
    size_t pos = 0;

    EXPECT_THROW(readBool(buffer, pos), out_of_range);
}

TEST(CodecTest, WriteShortString) {
    vector<uint8_t> buffer;
    writeShortString(buffer, "Cat");
    vector<uint8_t> expected = { 0x00, 0x03, 0x43, 0x61, 0x74 };

    EXPECT_EQ(buffer, expected);
}

TEST(CodecTest, ReadShortString) {
    vector<uint8_t> buffer = {0x00, 0x03, 0x43, 0x61, 0x74};
    size_t pos = 0;
    string expected = "Cat";

    EXPECT_EQ(readShortString(buffer, pos), expected);
    EXPECT_EQ(pos, 5);
}

TEST(CodecTest, EmptyShortString) {
    vector<uint8_t> buffer = {0x00, 0x00};
    size_t pos = 0;

    string result = readShortString(buffer, pos);

    EXPECT_EQ(result, "");
    EXPECT_EQ(pos, 2);
}

TEST(CodecTest, Utf8ShortString) {
    vector<uint8_t> buffer;
    writeShortString(buffer, "Кот");
    vector<uint8_t> expected = { 0x00, 0x06, 0xD0, 0x9A, 0xD0, 0xBE, 0xD1, 0x82 };

    EXPECT_EQ(buffer, expected);

    size_t pos = 0;
    string result = readShortString(buffer, pos);

    EXPECT_EQ(result, "Кот");
    EXPECT_EQ(pos, 8);
}

TEST(CodecTest, ShortStringNotEnoughBytes) {
    vector<uint8_t> buffer = { 0x00, 0x05, 0x43, 0x61, 0x74 };
    size_t pos = 0;

    EXPECT_THROW(readShortString(buffer, pos), out_of_range);
}

TEST(CodecTest, InvalidVersion) {
    vector<uint8_t> bytes(20, 0);
    bytes[0] = 'T';
    bytes[1] = 'S';
    bytes[2] = 'K';
    bytes[3] = '1';
    bytes[4] = 2;

    EXPECT_THROW(decodeHeader(bytes), invalid_argument);
}

TEST(CodecTest, InvalidMessageType) {
    vector<uint8_t> bytes(20, 0);
    bytes[0] = 'T';
    bytes[1] = 'S';
    bytes[2] = 'K';
    bytes[3] = '1';
    bytes[4] = 1;
    bytes[5] = 4;

    EXPECT_THROW(decodeHeader(bytes), invalid_argument);
}

TEST(CodecTest, WriteU8) {
    vector<uint8_t> buffer;

    writeU8(buffer, 0x12);
    writeU8(buffer, 0xFF);

    vector<uint8_t> expected = {0x12, 0xFF};

    EXPECT_EQ(buffer, expected);
}

TEST(CodecTest, ReadU8) {
    vector<uint8_t> buffer = {0x12, 0xFF};
    size_t pos = 0;

    EXPECT_EQ(readU8(buffer, pos), 0x12);
    EXPECT_EQ(readU8(buffer, pos), 0xFF);
    EXPECT_EQ(pos, 2);
}

TEST(CodecTest, ReadU8ShortBuffer) {
    vector<uint8_t> buffer;
    size_t pos = 0;

    EXPECT_THROW(readU8(buffer, pos), out_of_range);
    EXPECT_EQ(pos, 0);
}

TEST(CodecTest, U16Boundary) {
    vector<uint8_t> buffer;

    writeU16(buffer, 0);
    writeU16(buffer, 0xFFFF);

    vector<uint8_t> expected = {
        0x00, 0x00,
        0xFF, 0xFF
    };

    EXPECT_EQ(buffer, expected);

    size_t pos = 0;

    EXPECT_EQ(readU16(buffer, pos), 0);
    EXPECT_EQ(readU16(buffer, pos), 0xFFFF);
    EXPECT_EQ(pos, 4);
}

TEST(CodecTest, U32Boundary) {
    vector<uint8_t> buffer;

    writeU32(buffer, 0);
    writeU32(buffer, 0xFFFFFFFF);

    vector<uint8_t> expected = {
        0x00, 0x00, 0x00, 0x00,
        0xFF, 0xFF, 0xFF, 0xFF
    };

    EXPECT_EQ(buffer, expected);

    size_t pos = 0;

    EXPECT_EQ(readU32(buffer, pos), 0u);
    EXPECT_EQ(readU32(buffer, pos), 0xFFFFFFFFu);
    EXPECT_EQ(pos, 8);
}

TEST(CodecTest, U64Boundary) {
    vector<uint8_t> buffer;

    writeU64(buffer, 0);
    writeU64(buffer, 0xFFFFFFFFFFFFFFFFULL);

    vector<uint8_t> expected = {
        0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00,
        0xFF, 0xFF, 0xFF, 0xFF,
        0xFF, 0xFF, 0xFF, 0xFF
    };

    EXPECT_EQ(buffer, expected);

    size_t pos = 0;

    EXPECT_EQ(readU64(buffer, pos), 0ULL);
    EXPECT_EQ(readU64(buffer, pos), 0xFFFFFFFFFFFFFFFFULL);
    EXPECT_EQ(pos, 16);
}

TEST(CodecTest, ShortStringMaximumLength) {
    string value(65535, 'a');
    vector<uint8_t> buffer;
    writeShortString(buffer, value);

    EXPECT_EQ(buffer.size(), 65537);
    EXPECT_EQ(buffer[0], 0xFF);
    EXPECT_EQ(buffer[1], 0xFF);

    size_t pos = 0;

    EXPECT_EQ(readShortString(buffer, pos), value);
    EXPECT_EQ(pos, buffer.size());
}

TEST(CodecTest, ShortStringTooLong) {
    string value(65536, 'a');
    vector<uint8_t> buffer;

    EXPECT_THROW(writeShortString(buffer, value), out_of_range);
    EXPECT_TRUE(buffer.empty());
}

TEST(CodecTest, ShortStringIncompleteLength) {
    vector<uint8_t> buffer = {0x00};
    size_t pos = 0;

    EXPECT_THROW(readShortString(buffer, pos), out_of_range);
}

TEST(CodecTest, FrameRoundTrip) {
    Frame frame;
    frame.header = {
        1,
        2,
        0x0102,
        0x0102030405060708ULL,
        0
    };
    frame.payload = {0xAA, 0xBB, 0xCC};

    vector<uint8_t> bytes = encodeFrame(frame);

    Frame decoded = decodeFrame(bytes);

    EXPECT_EQ(decoded.header.version, frame.header.version);
    EXPECT_EQ(decoded.header.message_type, frame.header.message_type);
    EXPECT_EQ(decoded.header.command, frame.header.command);
    EXPECT_EQ(decoded.header.request_id, frame.header.request_id);
    EXPECT_EQ(decoded.header.payload_length, 3);
    EXPECT_EQ(decoded.payload, frame.payload);
}

TEST(CodecTest, WriteLongString) {
    vector<uint8_t> buffer;
    writeLongString(buffer, "Cat");
    vector<uint8_t> expected = { 0x00, 0x00, 0x00, 0x03, 0x43, 0x61, 0x74 };

    EXPECT_EQ(buffer, expected);
}

TEST(CodecTest, ReadLongString) {
    vector<uint8_t> buffer = {
        0x00, 0x00, 0x00, 0x03,
        0x43, 0x61, 0x74
    };
    size_t pos = 0;

    EXPECT_EQ(readLongString(buffer, pos), "Cat");
    EXPECT_EQ(pos, 7);
}

TEST(CodecTest, EmptyLongString) {
    vector<uint8_t> buffer;
    writeLongString(buffer, "");
    vector<uint8_t> expected = { 0x00, 0x00, 0x00, 0x00 };

    EXPECT_EQ(buffer, expected);

    size_t pos = 0;

    EXPECT_EQ(readLongString(buffer, pos), "");
    EXPECT_EQ(pos, 4);
}

TEST(CodecTest, Utf8LongString) {
    vector<uint8_t> buffer;
    writeLongString(buffer, "Кот");
    vector<uint8_t> expected = {
        0x00, 0x00, 0x00, 0x06,
        0xD0, 0x9A,
        0xD0, 0xBE,
        0xD1, 0x82
    };

    EXPECT_EQ(buffer, expected);

    size_t pos = 0;
    string result = readLongString(buffer, pos);

    EXPECT_EQ(result, "Кот");
    EXPECT_EQ(pos, 10);
}

TEST(CodecTest, LongStringNotEnoughBytes) {
    vector<uint8_t> buffer = { 0x00, 0x00, 0x00, 0x05, 0x43, 0x61, 0x74 };
    size_t pos = 0;

    EXPECT_THROW(readLongString(buffer, pos), out_of_range);
}

TEST(CodecTest, LongStringIncompleteLength) {
    vector<uint8_t> buffer = { 0x00, 0x00, 0x00 };
    size_t pos = 0;

    EXPECT_THROW(readLongString(buffer, pos), out_of_range);
}

TEST(CodecTest, WriteTask) {
    WireTask task{"1", "job", "Hi", 5, 1, 1, 2, ""};
    vector<uint8_t> buffer;
    writeTask(buffer, task);
    vector<uint8_t> expected = {
        0x00, 0x01, 0x31,
        0x00, 0x03, 0x6A, 0x6F, 0x62,
        0x00, 0x00, 0x00, 0x02, 0x48, 0x69,
        0x05,
        0x01,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02,
        0x00, 0x00
    };

    EXPECT_EQ(buffer, expected);
}

TEST(CodecTest, ReadTask) {
    vector<uint8_t> buffer = {
        0x00, 0x01, 0x31,
        0x00, 0x03, 0x6A, 0x6F, 0x62,
        0x00, 0x00, 0x00, 0x02, 0x48, 0x69,
        0x05,
        0x01,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02,
        0x00, 0x00
    };
    size_t pos = 0;
    WireTask task = readTask(buffer, pos);

    EXPECT_EQ(task.id, "1");
    EXPECT_EQ(task.type, "job");
    EXPECT_EQ(task.payload, "Hi");
    EXPECT_EQ(task.priority, 5);
    EXPECT_EQ(task.status, 1);
    EXPECT_EQ(task.created_at, 1);
    EXPECT_EQ(task.updated_at, 2);
    EXPECT_EQ(task.error, "");
    EXPECT_EQ(pos, buffer.size());
}

TEST(CodecTest, TaskRoundTrip) {
    WireTask task{"15", "test", "Hello", 10, 2, 100, 200, ""};

    vector<uint8_t> buffer;
    writeTask(buffer, task);

    size_t pos = 0;
    WireTask result = readTask(buffer, pos);

    EXPECT_EQ(result.id, task.id);
    EXPECT_EQ(result.type, task.type);
    EXPECT_EQ(result.payload, task.payload);
    EXPECT_EQ(result.priority, task.priority);
    EXPECT_EQ(result.status, task.status);
    EXPECT_EQ(result.created_at, task.created_at);
    EXPECT_EQ(result.updated_at, task.updated_at);
    EXPECT_EQ(result.error, task.error);
    EXPECT_EQ(pos, buffer.size());
}

TEST(CodecTest, InvalidTaskPriority) {
    WireTask task{"1", "job", "Hi", 101, 1, 1, 2, ""};
    vector<uint8_t> buffer;

    EXPECT_THROW(writeTask(buffer, task), invalid_argument);
    EXPECT_TRUE(buffer.empty());
}

TEST(CodecTest, InvalidTaskStatus) {
    WireTask task{"1", "job", "Hi", 5, 6, 1, 2, ""};
    vector<uint8_t> buffer;

    EXPECT_THROW(writeTask(buffer, task), invalid_argument);
    EXPECT_TRUE(buffer.empty());
}

TEST(CodecTest, TaskNotEnoughBytes) {
    vector<uint8_t> buffer = {
        0x00, 0x01, 0x31,
        0x00, 0x03, 0x6A, 0x6F, 0x62
    };
    size_t pos = 0;

    EXPECT_THROW(readTask(buffer, pos), out_of_range);
}

TEST(CodecTest, InvalidTaskPriorityRead) {
    vector<uint8_t> buffer(28, 0);
    buffer[8] = 101;
    buffer[9] = 1;
    size_t pos = 0;

    EXPECT_THROW(readTask(buffer, pos), invalid_argument);
}

TEST(CodecTest, InvalidTaskStatusRead) {
    vector<uint8_t> buffer(28, 0);
    buffer[8] = 5;
    buffer[9] = 6;
    size_t pos = 0;

    EXPECT_THROW(readTask(buffer, pos), invalid_argument);
}

TEST(CommandsTest, HelloRequest) {
    Frame frame = makeHelloRequest(7);
    vector<uint8_t> bytes = encodeFrame(frame);
    vector<uint8_t> expected = {
        0x54, 0x53, 0x4B, 0x31,
        0x01, 0x01,
        0x00, 0x01,
        0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x07,
        0x00, 0x00, 0x00, 0x01,
        0x01
    };

    EXPECT_EQ(bytes, expected);
}

TEST(CommandsTest, HelloResponse) {
    Frame frame = makeHelloResponse(7);
    vector<uint8_t> bytes = encodeFrame(frame);
    vector<uint8_t> expected = {
        0x54, 0x53, 0x4B, 0x31,
        0x01, 0x02,
        0x00, 0x01,
        0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x07,
        0x00, 0x00, 0x00, 0x01,
        0x01
    };

    EXPECT_EQ(bytes, expected);
}

TEST(CommandsTest, PingRequest) {
    Frame frame = makePingRequest(7);
    vector<uint8_t> bytes = encodeFrame(frame);
    vector<uint8_t> expected = {
        0x54, 0x53, 0x4B, 0x31,
        0x01, 0x01,
        0x00, 0x03,
        0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x07,
        0x00, 0x00, 0x00, 0x00
    };

    EXPECT_EQ(bytes, expected);
}

TEST(CommandsTest, PingResponse) {
    Frame frame = makePingResponse(7);
    vector<uint8_t> bytes = encodeFrame(frame);
    vector<uint8_t> expected = {
        0x54, 0x53, 0x4B, 0x31,
        0x01, 0x02,
        0x00, 0x03,
        0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x07,
        0x00, 0x00, 0x00, 0x00
    };

    EXPECT_EQ(bytes, expected);
}

TEST(CommandsTest, QuitRequest) {
    Frame frame = makeQuitRequest(7);
    vector<uint8_t> bytes = encodeFrame(frame);
    vector<uint8_t> expected = {
        0x54, 0x53, 0x4B, 0x31,
        0x01, 0x01,
        0x00, 0x04,
        0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x07,
        0x00, 0x00, 0x00, 0x00
    };

    EXPECT_EQ(bytes, expected);
}

TEST(CommandsTest, QuitResponset) {
    Frame frame = makeQuitResponse(7);
    vector<uint8_t> bytes = encodeFrame(frame);
    vector<uint8_t> expected = {
        0x54, 0x53, 0x4B, 0x31,
        0x01, 0x02,
        0x00, 0x04,
        0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x07,
        0x00, 0x00, 0x00, 0x00
    };

    EXPECT_EQ(bytes, expected);
}

TEST(CommandsTest, AuthRequest) {
    Frame frame = makeAuthRequest(7, "abc");
    vector<uint8_t> bytes = encodeFrame(frame);
    vector<uint8_t> expected = {
        0x54, 0x53, 0x4B, 0x31,
        0x01, 0x01,
        0x00, 0x02,
        0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x07,
        0x00, 0x00, 0x00, 0x05,
        0x00, 0x03, 0x61, 0x62, 0x63
    };

    EXPECT_EQ(bytes, expected);
}

TEST(CommandsTest, AuthResponse) {
    Frame frame = makeAuthResponse(7);
    vector<uint8_t> bytes = encodeFrame(frame);
    vector<uint8_t> expected = {
        0x54, 0x53, 0x4B, 0x31,
        0x01, 0x02,
        0x00, 0x02,
        0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x07,
        0x00, 0x00, 0x00, 0x00
    };

    EXPECT_EQ(bytes, expected);
}

TEST(CommandsTest, CreateRequest) {
    Frame frame = makeCreateRequest(7, "job", 5, "Hi");
    vector<uint8_t> bytes = encodeFrame(frame);
    vector<uint8_t> expected = {
        0x54, 0x53, 0x4B, 0x31,
        0x01, 0x01,
        0x01, 0x01,
        0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x07,
        0x00, 0x00, 0x00, 0x0C,
        0x00, 0x03, 0x6A, 0x6F, 0x62,
        0x05,
        0x00, 0x00, 0x00, 0x02, 0x48, 0x69
    };

    EXPECT_EQ(bytes, expected);
}

TEST(CommandsTest, CreateResponse) {
    Frame frame = makeCreateResponse(7, "15");
    vector<uint8_t> bytes = encodeFrame(frame);
    vector<uint8_t> expected = {
        0x54, 0x53, 0x4B, 0x31,
        0x01, 0x02,
        0x01, 0x01,
        0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x07,
        0x00, 0x00, 0x00, 0x04,
        0x00, 0x02, 0x31, 0x35
    };

    EXPECT_EQ(bytes, expected);
}

TEST(CommandsTest, GetRequest) {
    Frame frame = makeGetRequest(7, "15");
    vector<uint8_t> bytes = encodeFrame(frame);
    vector<uint8_t> expected = {
        0x54, 0x53, 0x4B, 0x31,
        0x01, 0x01,
        0x01, 0x02,
        0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x07,
        0x00, 0x00, 0x00, 0x04,
        0x00, 0x02, 0x31, 0x35
    };

    EXPECT_EQ(bytes, expected);
}


TEST(CommandsTest, GetResponse) {
    WireTask task{"1", "job", "Hi", 5, 1, 1, 2, ""};
    Frame frame = makeGetResponse(7, task);
    vector<uint8_t> bytes = encodeFrame(frame);
    vector<uint8_t> expected = {
        0x54, 0x53, 0x4B, 0x31,
        0x01, 0x02,
        0x01, 0x02,
        0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x07,
        0x00, 0x00, 0x00, 0x22,
        0x00, 0x01, 0x31,
        0x00, 0x03, 0x6A, 0x6F, 0x62,
        0x00, 0x00, 0x00, 0x02, 0x48, 0x69,
        0x05,
        0x01,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02,
        0x00, 0x00
    };

    EXPECT_EQ(bytes, expected);
}

TEST(CommandsTest, ListResponseEmpty) {
    vector<WireTask> tasks;
    Frame frame = makeListResponse(7, tasks);
    vector<uint8_t> bytes = encodeFrame(frame);
    vector<uint8_t> expected = {
        0x54, 0x53, 0x4B, 0x31,
        0x01, 0x02,
        0x01, 0x03,
        0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x07,
        0x00, 0x00, 0x00, 0x04,
        0x00, 0x00, 0x00, 0x00
    };

    EXPECT_EQ(bytes, expected);
}

TEST(CommandsTest, ListRequestNoFilter) {
    Frame frame = makeListRequest(7, false, 0);
    vector<uint8_t> bytes = encodeFrame(frame);
    vector<uint8_t> expected = {
        0x54, 0x53, 0x4B, 0x31,
        0x01, 0x01,
        0x01, 0x03,
        0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x07,
        0x00, 0x00, 0x00, 0x01,
        0x00
    };

    EXPECT_EQ(bytes, expected);
}

TEST(CommandsTest, ListRequestWithFilter) {
    Frame frame = makeListRequest(7, true, 2);
    vector<uint8_t> bytes = encodeFrame(frame);
    vector<uint8_t> expected = {
        0x54, 0x53, 0x4B, 0x31,
        0x01, 0x01,
        0x01, 0x03,
        0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x07,
        0x00, 0x00, 0x00, 0x02,
        0x01, 0x02
    };

    EXPECT_EQ(bytes, expected);
}


TEST(CommandsTest, ListResponseTwoTasks) {
    vector<WireTask> tasks = {
        {"1", "job", "Hi", 5, 1, 1, 2, ""},
        {"2", "x", "", 10, 2, 3, 4, ""}
    };
    Frame frame = makeListResponse(7, tasks);
    vector<uint8_t> bytes = encodeFrame(frame);
    vector<uint8_t> expected = {
        0x54, 0x53, 0x4B, 0x31,
        0x01, 0x02,
        0x01, 0x03,
        0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x07,
        0x00, 0x00, 0x00, 0x44,

        0x00, 0x00, 0x00, 0x02,

        0x00, 0x01, 0x31,
        0x00, 0x03, 0x6A, 0x6F, 0x62,
        0x00, 0x00, 0x00, 0x02, 0x48, 0x69,
        0x05,
        0x01,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02,
        0x00, 0x00,

        0x00, 0x01, 0x32,
        0x00, 0x01, 0x78,
        0x00, 0x00, 0x00, 0x00,
        0x0A,
        0x02,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04,
        0x00, 0x00
    };

    EXPECT_EQ(bytes, expected);
}

TEST(CommandsTest, StartNextRequest) {
    Frame frame = makeStartNextRequest(7);
    vector<uint8_t> bytes = encodeFrame(frame);
    vector<uint8_t> expected = {
        0x54, 0x53, 0x4B, 0x31,
        0x01, 0x01,
        0x01, 0x04,
        0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x07,
        0x00, 0x00, 0x00, 0x00
    };

    EXPECT_EQ(bytes, expected);
}

TEST(CommandsTest, StartNextResponse) {
    WireTask task{"1", "job", "Hi", 5, 2, 1, 2, ""};
    Frame frame = makeStartNextResponse(7, task);
    vector<uint8_t> bytes = encodeFrame(frame);
    vector<uint8_t> expected = {
        0x54, 0x53, 0x4B, 0x31,
        0x01, 0x02,
        0x01, 0x04,
        0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x07,
        0x00, 0x00, 0x00, 0x22,

        0x00, 0x01, 0x31,
        0x00, 0x03, 0x6A, 0x6F, 0x62,
        0x00, 0x00, 0x00, 0x02, 0x48, 0x69,
        0x05,
        0x02,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02,
        0x00, 0x00
    };

    EXPECT_EQ(bytes, expected);
}

TEST(CommandsTest, CompleteRequest) {
    Frame frame = makeCompleteRequest(7, "15");
    vector<uint8_t> bytes = encodeFrame(frame);

    vector<uint8_t> expected = {
        0x54, 0x53, 0x4B, 0x31,
        0x01, 0x01,
        0x01, 0x05,
        0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x07,
        0x00, 0x00, 0x00, 0x04,
        0x00, 0x02, 0x31, 0x35
    };

    EXPECT_EQ(bytes, expected);
}

TEST(CommandsTest, CompleteResponse) {
    WireTask task{"1", "job", "Hi", 5, 3, 1, 2, ""};

    Frame frame = makeCompleteResponse(7, task);
    vector<uint8_t> bytes = encodeFrame(frame);

    vector<uint8_t> expected = {
        0x54, 0x53, 0x4B, 0x31,
        0x01, 0x02,
        0x01, 0x05,
        0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x07,
        0x00, 0x00, 0x00, 0x22,

        0x00, 0x01, 0x31,
        0x00, 0x03, 0x6A, 0x6F, 0x62,
        0x00, 0x00, 0x00, 0x02, 0x48, 0x69,
        0x05,
        0x03,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02,
        0x00, 0x00
    };

    EXPECT_EQ(bytes, expected);
}

TEST(CommandsTest, FailRequest) {
    Frame frame = makeFailRequest(7, "15", "Oops");
    vector<uint8_t> bytes = encodeFrame(frame);
    vector<uint8_t> expected = {
        0x54, 0x53, 0x4B, 0x31,
        0x01, 0x01,
        0x01, 0x06,
        0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x07,
        0x00, 0x00, 0x00, 0x0A,
        0x00, 0x02, 0x31, 0x35,
        0x00, 0x04, 0x4F, 0x6F, 0x70, 0x73
    };

    EXPECT_EQ(bytes, expected);
}

TEST(CommandsTest, FailResponse) {
    WireTask task{"1", "job", "Hi", 5, 4, 1, 2, "Oops"};
    Frame frame = makeFailResponse(7, task);
    vector<uint8_t> bytes = encodeFrame(frame);
    vector<uint8_t> expected = {
        0x54, 0x53, 0x4B, 0x31,
        0x01, 0x02,
        0x01, 0x06,
        0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x07,
        0x00, 0x00, 0x00, 0x26,

        0x00, 0x01, 0x31,
        0x00, 0x03, 0x6A, 0x6F, 0x62,
        0x00, 0x00, 0x00, 0x02, 0x48, 0x69,
        0x05,
        0x04,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02,
        0x00, 0x04, 0x4F, 0x6F, 0x70, 0x73
    };

    EXPECT_EQ(bytes, expected);
}


TEST(CommandsTest, CancelRequest) {
    Frame frame = makeCancelRequest(7, "15");
    vector<uint8_t> bytes = encodeFrame(frame);
    vector<uint8_t> expected = {
        0x54, 0x53, 0x4B, 0x31,
        0x01, 0x01,
        0x01, 0x07,
        0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x07,
        0x00, 0x00, 0x00, 0x04,
        0x00, 0x02, 0x31, 0x35
    };

    EXPECT_EQ(bytes, expected);
}

TEST(CommandsTest, CancelResponse) {
    WireTask task{"1", "job", "Hi", 5, 5, 1, 2, ""};
    Frame frame = makeCancelResponse(7, task);
    vector<uint8_t> bytes = encodeFrame(frame);
    vector<uint8_t> expected = {
        0x54, 0x53, 0x4B, 0x31,
        0x01, 0x02,
        0x01, 0x07,
        0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x07,
        0x00, 0x00, 0x00, 0x22,

        0x00, 0x01, 0x31,
        0x00, 0x03, 0x6A, 0x6F, 0x62,
        0x00, 0x00, 0x00, 0x02, 0x48, 0x69,
        0x05,
        0x05,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02,
        0x00, 0x00
    };

    EXPECT_EQ(bytes, expected);
}

TEST(CommandsTest, StatsRequest) {
    Frame frame = makeStatsRequest(7);
    vector<uint8_t> bytes = encodeFrame(frame);
    vector<uint8_t> expected = {
        0x54, 0x53, 0x4B, 0x31,
        0x01, 0x01,
        0x01, 0x08,
        0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x07,
        0x00, 0x00, 0x00, 0x00
    };

    EXPECT_EQ(bytes, expected);
}

TEST(CommandsTest, StatsResponseWithoutPriority) {
    Frame frame = makeStatsResponse(7, 0, 0, 0, 0, 0, 0, false, 0);
    vector<uint8_t> bytes = encodeFrame(frame);

    vector<uint8_t> expected = {
        0x54, 0x53, 0x4B, 0x31,
        0x01, 0x02,
        0x01, 0x08,
        0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x07,
        0x00, 0x00, 0x00, 0x31,

        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,

        0x00
    };

    EXPECT_EQ(bytes, expected);
}

TEST(CommandsTest, StatsResponseWithPriority) {
    Frame frame = makeStatsResponse(7, 3, 1, 1, 1, 0, 0, true, 5);
    vector<uint8_t> bytes = encodeFrame(frame);

    vector<uint8_t> expected = {
        0x54, 0x53, 0x4B, 0x31,
        0x01, 0x02,
        0x01, 0x08,
        0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x07,
        0x00, 0x00, 0x00, 0x32,

        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,

        0x01,
        0x05
    };

    EXPECT_EQ(bytes, expected);
}

TEST(CommandsTest, ErrorResponse) {
    Frame frame = makeErrorResponse(7, 0x0102, 1, "Not found");
    vector<uint8_t> bytes = encodeFrame(frame);
    vector<uint8_t> expected = {
        0x54, 0x53, 0x4B, 0x31,
        0x01, 0x03,
        0x01, 0x02,
        0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x07,
        0x00, 0x00, 0x00, 0x0D,
        0x00, 0x01,
        0x00, 0x09,
        0x4E, 0x6F, 0x74, 0x20, 0x66,
        0x6F, 0x75, 0x6E, 0x64
    };

    EXPECT_EQ(bytes, expected);
}