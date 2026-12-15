// Data-link protocol: CRC, packet framing, the stream parser's recovery, and the payload layouts.
#include <gtest/gtest.h>
#include <cstring>
#include <random>
#include <vector>
#include "app/telemetry.hpp"
#include "comms/crc16.hpp"
#include "comms/packet.hpp"

using comms::PacketParser;
using comms::PacketType;

namespace {

std::vector<std::uint8_t> make_packet(PacketType type, std::uint16_t seq, std::vector<std::uint8_t> payload)
{
    std::vector<std::uint8_t> out(comms::kMaxPacket);
    const std::size_t n = comms::encode_packet(type, seq, payload.data(), payload.size(), out.data(), out.size());
    out.resize(n);
    return out;
}

// Feeds a byte stream through a parser and returns the sequence numbers of the packets received
std::vector<std::uint16_t> parse_all(PacketParser& p, const std::vector<std::uint8_t>& stream)
{
    std::vector<std::uint16_t> seqs;
    for (std::uint8_t b : stream) {
        if (p.feed(b)) { seqs.push_back(p.seq()); }
    }
    while (p.finish()) { seqs.push_back(p.seq()); }
    return seqs;
}

void append(std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b) { a.insert(a.end(), b.begin(), b.end()); }

} // namespace

TEST(Crc16, StandardCheckValue)
{
    const char* check = "123456789";
    EXPECT_EQ(comms::crc16(reinterpret_cast<const std::uint8_t*>(check), 9), 0x29B1);
}

TEST(Crc16, EmptyInputGivesInitialValue)
{
    EXPECT_EQ(comms::crc16(nullptr, 0), 0xFFFF);
}

TEST(Crc16, IncrementalEqualsOneShot)
{
    const std::uint8_t data[] = {1, 2, 3, 4, 5, 6, 7, 8};
    const auto part = comms::crc16_update(comms::kCrc16Init, data, 3);
    EXPECT_EQ(comms::crc16_update(part, data + 3, 5), comms::crc16(data, 8));
}

TEST(Packet, HasDocumentedLayout)
{
    const auto p = make_packet(PacketType::Stats, 0x1234, {0xDE, 0xAD});
    ASSERT_EQ(p.size(), 12u);
    const std::vector<std::uint8_t> header = {0xAA, 0x55, 0x01, 0x02, 0x34, 0x12, 0x02, 0x00, 0xDE, 0xAD};
    EXPECT_TRUE(std::equal(header.begin(), header.end(), p.begin()));
    const std::uint16_t crc = comms::crc16(p.data() + 2, 8);
    EXPECT_EQ(p[10], crc & 0xFF);   // little-endian CRC
    EXPECT_EQ(p[11], crc >> 8);
}

TEST(Packet, EncoderRefusesWhatDoesNotFit)
{
    std::vector<std::uint8_t> big(comms::kMaxPayload + 1);
    std::uint8_t out[comms::kMaxPacket + 10];
    EXPECT_EQ(comms::encode_packet(PacketType::Data, 0, big.data(), big.size(), out, sizeof out), 0u);
    std::uint8_t tiny[5];
    EXPECT_EQ(comms::encode_packet(PacketType::Data, 0, big.data(), 1, tiny, sizeof tiny), 0u);
}

TEST(Parser, RoundTrip)
{
    PacketParser p;
    const auto pkt = make_packet(PacketType::Data, 7, {10, 20, 30});
    std::vector<std::uint16_t> got = parse_all(p, pkt);
    ASSERT_EQ(got.size(), 1u);
    EXPECT_EQ(p.type(), PacketType::Data);
    EXPECT_EQ(p.seq(), 7);
    ASSERT_EQ(p.payload_len(), 3u);
    EXPECT_EQ(p.payload()[2], 30);
    EXPECT_EQ(p.crc_errors(), 0u);
}

TEST(Parser, SkipsGarbageBeforeAPacket)
{
    PacketParser p;
    std::vector<std::uint8_t> s = {0x00, 0xAA, 0x13, 0x55, 0xAA, 0xAA};
    append(s, make_packet(PacketType::Data, 1, {1, 2}));
    EXPECT_EQ(parse_all(p, s), (std::vector<std::uint16_t>{1}));
}

TEST(Parser, RejectsCorruptedPacketAndRecoversNextOne)
{
    PacketParser p;
    auto bad = make_packet(PacketType::Data, 1, {1, 2, 3, 4});
    bad[9] ^= 0x01;   // flip one payload bit
    std::vector<std::uint8_t> s = bad;
    append(s, make_packet(PacketType::Data, 2, {5, 6}));
    EXPECT_EQ(parse_all(p, s), (std::vector<std::uint16_t>{2}));
    EXPECT_GE(p.crc_errors(), 1u);
}

TEST(Parser, RecoversFromATruncatedPacketInALiveStream)
{
    // Packet 1 promises 40 payload bytes but loses most of them on the wire. The parser waits
    // for 50 bytes, the CRC fails, and it finds packets 2..8 inside what it buffered: delayed,
    // not lost. Only feed() is used here, as in a live stream that keeps going.
    PacketParser p;
    auto cut = make_packet(PacketType::Data, 1, std::vector<std::uint8_t>(40, 0x11));
    cut.resize(20);
    std::vector<std::uint8_t> s = cut;
    for (std::uint16_t seq = 2; seq <= 8; ++seq) { append(s, make_packet(PacketType::Data, seq, {9})); }
    std::vector<std::uint16_t> got;
    for (std::uint8_t b : s) {
        if (p.feed(b)) { got.push_back(p.seq()); }
    }
    while (p.finish()) { got.push_back(p.seq()); }
    EXPECT_EQ(got, (std::vector<std::uint16_t>{2, 3, 4, 5, 6, 7, 8}));
}

TEST(Parser, FinishRecoversPacketsAtTheEndOfACapture)
{
    PacketParser p;
    auto cut = make_packet(PacketType::Data, 1, std::vector<std::uint8_t>(40, 0x11));
    cut.resize(20);
    std::vector<std::uint8_t> s = cut;
    append(s, make_packet(PacketType::Data, 2, {9}));   // stream ends before 50 bytes arrive
    EXPECT_EQ(parse_all(p, s), (std::vector<std::uint16_t>{2}));
}

TEST(Parser, IgnoresSyncBytesInsideAPayload)
{
    PacketParser p;
    std::vector<std::uint8_t> s = make_packet(PacketType::Data, 1, {0xAA, 0x55, 0x01, 0x01, 0x00, 0x00, 0x05, 0x00});
    append(s, make_packet(PacketType::Data, 2, {0}));
    EXPECT_EQ(parse_all(p, s), (std::vector<std::uint16_t>{1, 2}));
    EXPECT_EQ(p.crc_errors(), 0u);
}

// Random noise with packets mixed in: every intact packet must come out, in order
TEST(Parser, FindsEveryPacketInRandomNoise)
{
    std::mt19937 rng(1234);
    std::uniform_int_distribution<int> byte(0, 255), noise_len(0, 30), payload_len(0, 200);
    std::vector<std::uint8_t> stream;
    std::vector<std::uint16_t> expected;
    for (std::uint16_t seq = 0; seq < 300; ++seq) {
        for (int i = noise_len(rng); i > 0; --i) { stream.push_back(static_cast<std::uint8_t>(byte(rng))); }
        std::vector<std::uint8_t> payload(payload_len(rng));
        for (auto& b : payload) { b = static_cast<std::uint8_t>(byte(rng)); }
        append(stream, make_packet(PacketType::Data, seq, payload));
        expected.push_back(seq);
    }
    PacketParser p;
    EXPECT_EQ(parse_all(p, stream), expected);
}

TEST(Telemetry, DataBlockRoundTrip)
{
    app::FilteredBlock b{};
    b.first_seq = 640;
    b.first_t_ms = 1282;
    b.dsp_cycles = 6861;
    b.flags = app::FilteredBlock::kFlagGapBefore;
    for (std::size_t i = 0; i < app::kBlockSize; ++i) {
        b.raw[i] = 1.0f + 0.01f * static_cast<float>(i);
        b.filtered[i] = -0.3f + 0.02f * static_cast<float>(i);
    }
    std::uint8_t buf[app::kDataPayloadSize];
    ASSERT_EQ(app::encode_data_payload(b, buf, sizeof buf), app::kDataPayloadSize);

    app::DecodedBlock d{};
    ASSERT_TRUE(app::decode_data_payload(buf, sizeof buf, d));
    EXPECT_EQ(d.first_seq, 640u);
    EXPECT_EQ(d.first_t_ms, 1282u);
    EXPECT_EQ(d.n, app::kBlockSize);
    EXPECT_EQ(d.flags, app::FilteredBlock::kFlagGapBefore);
    EXPECT_EQ(d.period_ms, app::kSamplePeriodMs);
    EXPECT_EQ(d.dsp_cycles, 6861u);
    for (std::size_t i = 0; i < app::kBlockSize; ++i) {
        EXPECT_NEAR(d.raw[i], b.raw[i], 0.5e-4f);           // resolution 0.1 mg
        EXPECT_NEAR(d.filtered[i], b.filtered[i], 0.5e-4f);
    }
}

TEST(Telemetry, TenthMgScalingClampsAndKeepsSign)
{
    EXPECT_EQ(app::to_tenth_mg(0.0f), 0);
    EXPECT_EQ(app::to_tenth_mg(0.499956f), 5000);
    EXPECT_EQ(app::to_tenth_mg(-0.249856f), -2499);
    EXPECT_EQ(app::to_tenth_mg(5.0f), 32767);      // beyond int16: clamp, don't wrap
    EXPECT_EQ(app::to_tenth_mg(-5.0f), -32768);
}

TEST(Telemetry, StatsRoundTrip)
{
    app::TelemetryStats s{1000, 500, 1, 2, 3, 15, 4, 6862, 16, 5, 32752, 32680};
    std::uint8_t buf[app::kStatsPayloadSize];
    ASSERT_EQ(app::encode_stats_payload(s, buf, sizeof buf), app::kStatsPayloadSize);
    app::TelemetryStats d{};
    ASSERT_TRUE(app::decode_stats_payload(buf, sizeof buf, d));
    EXPECT_EQ(std::memcmp(&s, &d, sizeof s), 0);
}
