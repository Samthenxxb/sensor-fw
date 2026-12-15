# Data link protocol (USART3)

Thread 3 sends every sample, raw and filtered, to the host as binary packets on **USART3**
(PB10 TX, 115200 baud, 8N1). USART2 stays a human-readable text console.

Implementations: `firmware/comms/packet.{hpp,cpp}` and `firmware/app/telemetry.{hpp,cpp}` (C++),
`tools/packets.py` (Python). Both are unit-tested against each other's rules.

## Packet frame

All multi-byte fields are little-endian.

| Offset | Size | Field |
|---|---|---|
| 0 | 2 | Sync bytes `0xAA 0x55` |
| 2 | 1 | Protocol version (`1`) |
| 3 | 1 | Packet type: `0x01` Data, `0x02` Stats |
| 4 | 2 | Packet sequence number. It goes up by 1 per packet and wraps at 65535. A jump means packets were lost |
| 6 | 2 | Payload length N (0–256) |
| 8 | N | Payload |
| 8+N | 2 | CRC-16/CCITT-FALSE over bytes 2 … 8+N−1, i.e. everything after the sync bytes |

**CRC-16/CCITT-FALSE:** polynomial `0x1021`, initial value `0xFFFF`, no bit reflection, no final XOR.
Check value: `crc16("123456789") = 0x29B1`.

**Receiving:** search for `AA 55`, read the 8-byte header, wait for N + 2 more bytes, and accept
the packet only if the CRC matches. On a bad CRC or an impossible header (wrong version, N > 256),
skip one byte and search again. A corrupted packet therefore never hides the good packet after it.

## Data packet (type 0x01), 144-byte payload

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | Sequence number of the block's first sample |
| 4 | 4 | Time of the first sample, ms since the scheduler started |
| 8 | 1 | Number of samples n (32) |
| 9 | 1 | Flags. Bit 0: samples were lost just before this block |
| 10 | 2 | Sample period in ms (2, i.e. 500 Hz) |
| 12 | 4 | CPU cycles the filter took for this block |
| 16 | 2·n | Raw samples, int16, units of 0.1 mg |
| 16+2n | 2·n | Filtered samples, int16, units of 0.1 mg |

Sample *i* was taken at `first_t + i · period` and has sequence number `first_seq + i`.
Values outside ±3.2767 g are clamped. The sensor's own range is ±2 g.

**Bandwidth:** 154 bytes every 64 ms is about 2.4 kB/s, roughly 21% of a 115200-baud link.

## Stats packet (type 0x02), 48-byte payload, once a second

Twelve u32 values, in this order:
`uptime_ms, samples, read_errors, dropped_samples, gaps, dsp_blocks, dropped_blocks,
dsp_max_cycles, tx_packets, tx_dropped, heap_free, heap_min_free`.

## Tools

```bash
python3 tools/uart_decoder.py                 # live, from Renode's TCP port 3456 (renode/run.resc)
python3 tools/uart_decoder.py --plot          # live plot of raw vs. filtered
python3 tools/uart_decoder.py --run 600       # 10-minute headless link test: PASS/FAIL
python3 tools/uart_decoder.py --serial /dev/ttyUSB0   # real hardware
python3 tools/packets.py                      # protocol self-test
```

**Fault injection:** building with `-DFW_DEMO_CORRUPT_PACKETS=ON` damages one byte of every 50th
packet *after* its CRC is computed, as noise on the wire would. The decoder must reject exactly
those packets and recover every packet after them.
