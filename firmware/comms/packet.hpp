#pragma once
#include <cstddef>
#include <cstdint>

namespace comms {

// Wire format of every packet on the data link (all multi-byte fields little-endian):
//
//   offset  size  field
//   0       2     sync bytes 0xAA 0x55
//   2       1     protocol version (1)
//   3       1     packet type (see PacketType)
//   4       2     packet sequence number: +1 per packet sent, wraps at 65535; a jump = lost packets
//   6       2     payload length N (0..kMaxPayload)
//   8       N     payload
//   8+N     2     CRC-16/CCITT-FALSE over bytes 2 .. 8+N-1 (everything after the sync bytes)
//
// A receiver finds the sync bytes, reads the header, and accepts the packet only if the CRC
// matches. On a bad CRC it moves on by one byte and searches for the next sync, so it recovers
// on its own from corrupted or missing bytes.
constexpr std::uint8_t kSync0 = 0xAA;
constexpr std::uint8_t kSync1 = 0x55;
constexpr std::uint8_t kProtocolVersion = 1;
constexpr std::size_t kHeaderSize = 8;
constexpr std::size_t kCrcSize = 2;
constexpr std::size_t kOverhead = kHeaderSize + kCrcSize;
constexpr std::size_t kMaxPayload = 256;
constexpr std::size_t kMaxPacket = kMaxPayload + kOverhead;

enum class PacketType : std::uint8_t {
    Data = 0x01,    // a block of raw + filtered samples (see app/telemetry.hpp)
    Stats = 0x02,   // once-a-second health counters
};

// Writes little-endian values into a buffer, refusing to overflow it
class ByteWriter {
public:
    ByteWriter(std::uint8_t* buf, std::size_t capacity) : buf_(buf), cap_(capacity) {}

    void u8(std::uint8_t v) { put(&v, 1); }
    void u16(std::uint16_t v) { const std::uint8_t b[2] = {static_cast<std::uint8_t>(v), static_cast<std::uint8_t>(v >> 8)}; put(b, 2); }
    void i16(std::int16_t v) { u16(static_cast<std::uint16_t>(v)); }
    void u32(std::uint32_t v)
    {
        const std::uint8_t b[4] = {static_cast<std::uint8_t>(v), static_cast<std::uint8_t>(v >> 8),
                                   static_cast<std::uint8_t>(v >> 16), static_cast<std::uint8_t>(v >> 24)};
        put(b, 4);
    }

    std::size_t size() const { return len_; }
    bool ok() const { return ok_; }   // false if anything didn't fit

private:
    void put(const std::uint8_t* b, std::size_t n)
    {
        if (len_ + n > cap_) { ok_ = false; return; }
        for (std::size_t i = 0; i < n; ++i) { buf_[len_++] = b[i]; }
    }

    std::uint8_t* buf_;
    std::size_t cap_;
    std::size_t len_ = 0;
    bool ok_ = true;
};

// Reads little-endian values back (used by the parser's users and by tests)
class ByteReader {
public:
    ByteReader(const std::uint8_t* buf, std::size_t len) : buf_(buf), len_(len) {}
    std::uint8_t u8() { return pos_ + 1 <= len_ ? buf_[pos_++] : fail(); }
    std::uint16_t u16() { const std::uint16_t lo = u8(); return static_cast<std::uint16_t>(lo | (u8() << 8)); }
    std::int16_t i16() { return static_cast<std::int16_t>(u16()); }
    std::uint32_t u32() { const std::uint32_t lo = u16(); return lo | (static_cast<std::uint32_t>(u16()) << 16); }
    bool ok() const { return ok_; }

private:
    std::uint8_t fail() { ok_ = false; return 0; }
    const std::uint8_t* buf_;
    std::size_t len_;
    std::size_t pos_ = 0;
    bool ok_ = true;
};

// Builds a complete packet in out. Returns its length, or 0 if it doesn't fit / payload too big.
std::size_t encode_packet(PacketType type, std::uint16_t seq, const std::uint8_t* payload, std::size_t len,
                          std::uint8_t* out, std::size_t out_capacity);

// Stream parser: feed it bytes as they arrive. When feed() (or poll()) returns true, a complete
// packet with a valid CRC is available through type()/seq()/payload()/payload_len() until the
// next call. Bytes that can't belong to a valid packet are skipped, one at a time, so a corrupted
// packet never hides the good packet after it. A damaged header can make the parser wait for up
// to one maximum-size packet of extra bytes before it notices; nothing is lost, just delayed.
// When a stream ends (e.g. at the end of a capture file), call finish() until it returns false:
// it gives up on any incomplete packet and returns whatever complete packets are left.
class PacketParser {
public:
    bool feed(std::uint8_t byte);
    bool finish();

    PacketType type() const { return static_cast<PacketType>(pkt_[3]); }
    std::uint16_t seq() const { return static_cast<std::uint16_t>(pkt_[4] | (pkt_[5] << 8)); }
    const std::uint8_t* payload() const { return &pkt_[kHeaderSize]; }
    std::size_t payload_len() const { return pkt_len_ - kOverhead; }

    std::uint32_t packets() const { return packets_; }
    std::uint32_t crc_errors() const { return crc_errors_; }
    std::uint32_t skipped_bytes() const { return skipped_; }   // bytes discarded while searching for packets

private:
    bool parse();
    void drop(std::size_t n);   // remove n bytes from the front of the buffer

    std::uint8_t buf_[kMaxPacket] = {};   // bytes received but not yet consumed
    std::size_t have_ = 0;
    std::uint8_t pkt_[kMaxPacket] = {};   // the last good packet
    std::size_t pkt_len_ = kOverhead;
    std::uint32_t packets_ = 0;
    std::uint32_t crc_errors_ = 0;
    std::uint32_t skipped_ = 0;
};

} // namespace comms
