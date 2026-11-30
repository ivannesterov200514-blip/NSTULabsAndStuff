#include <gtest/gtest.h>
#include <cstdint>
#include <vector>
#include <stdexcept>
#include "codec.h"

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