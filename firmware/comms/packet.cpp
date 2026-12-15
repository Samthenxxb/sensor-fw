#include "comms/packet.hpp"
#include "comms/crc16.hpp"

namespace comms {

std::size_t encode_packet(PacketType type, std::uint16_t seq, const std::uint8_t* payload, std::size_t len,
                          std::uint8_t* out, std::size_t out_capacity)
{
    if (len > kMaxPayload || len + kOverhead > out_capacity) {
        return 0;
    }
    ByteWriter w(out, out_capacity);
    w.u8(kSync0);
    w.u8(kSync1);
    w.u8(kProtocolVersion);
    w.u8(static_cast<std::uint8_t>(type));
    w.u16(seq);
    w.u16(static_cast<std::uint16_t>(len));
    for (std::size_t i = 0; i < len; ++i) {
        w.u8(payload[i]);
    }
    w.u16(crc16(out + 2, kHeaderSize - 2 + len));   // CRC covers everything after the sync bytes
    return w.ok() ? w.size() : 0;
}

bool PacketParser::feed(std::uint8_t byte)
{
    if (have_ == sizeof buf_) {
        drop(1);   // can only happen while discarding garbage
        ++skipped_;
    }
    buf_[have_++] = byte;
    return parse();
}

bool PacketParser::parse()
{
    for (;;) {
        // Discard anything that can't be the start of a packet
        if (have_ >= 1 && buf_[0] != kSync0) { drop(1); ++skipped_; continue; }
        if (have_ >= 2 && buf_[1] != kSync1) { drop(1); ++skipped_; continue; }
        if (have_ < kHeaderSize) { return false; }

        const std::size_t len = static_cast<std::size_t>(buf_[6] | (buf_[7] << 8));
        if (buf_[2] != kProtocolVersion || len > kMaxPayload) {
            drop(1);   // looked like sync, but the header is impossible: keep searching
            ++skipped_;
            continue;
        }
        const std::size_t total = len + kOverhead;
        if (have_ < total) { return false; }   // wait for the rest

        const std::size_t crc_pos = kHeaderSize + len;
        const auto received = static_cast<std::uint16_t>(buf_[crc_pos] | (buf_[crc_pos + 1] << 8));
        if (crc16(buf_ + 2, crc_pos - 2) != received) {
            ++crc_errors_;
            drop(1);   // the real next packet may start inside these bytes
            ++skipped_;
            continue;
        }
        for (std::size_t i = 0; i < total; ++i) { pkt_[i] = buf_[i]; }
        pkt_len_ = total;
        drop(total);
        ++packets_;
        return true;
    }
}

bool PacketParser::finish()
{
    for (;;) {
        if (parse()) { return true; }
        if (have_ == 0) { return false; }
        drop(1);   // incomplete and nothing more will arrive: skip a byte and look again
        ++skipped_;
    }
}

void PacketParser::drop(std::size_t n)
{
    for (std::size_t i = n; i < have_; ++i) { buf_[i - n] = buf_[i]; }
    have_ -= n;
}

} // namespace comms
