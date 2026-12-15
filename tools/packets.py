#!/usr/bin/env python3
"""Data-link protocol, PC side: the Python twin of firmware/comms/packet.hpp and app/telemetry.hpp.

Packet (little-endian): AA 55 | version u8 | type u8 | seq u16 | len u16 | payload | CRC-16 u16
CRC-16/CCITT-FALSE over everything after the two sync bytes.

Used by tools/uart_decoder.py, tools/check_samples.py and tools/check_filter.py.
Run it directly for a quick self-test:  python3 tools/packets.py
"""
import dataclasses
import pathlib
import socket
import struct
import subprocess
import time

ROOT = pathlib.Path(__file__).resolve().parent.parent

SYNC = b"\xAA\x55"
VERSION = 1
HEADER = 8
OVERHEAD = 10
MAX_PAYLOAD = 256
TYPE_DATA = 0x01
TYPE_STATS = 0x02
TENTH_MG_PER_G = 10000.0

STATS_FIELDS = ("uptime_ms", "samples", "read_errors", "dropped_samples", "gaps", "dsp_blocks",
                "dropped_blocks", "dsp_max_cycles", "tx_packets", "tx_dropped", "heap_free", "heap_min_free")


def _crc_table():
    table = []
    for i in range(256):
        crc = i << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
        table.append(crc)
    return table


_TABLE = _crc_table()


def crc16(data: bytes, crc: int = 0xFFFF) -> int:
    for b in data:
        crc = ((crc << 8) & 0xFFFF) ^ _TABLE[((crc >> 8) ^ b) & 0xFF]
    return crc


def encode(ptype: int, seq: int, payload: bytes) -> bytes:
    body = struct.pack("<BBHH", VERSION, ptype, seq & 0xFFFF, len(payload)) + payload
    return SYNC + body + struct.pack("<H", crc16(body))


@dataclasses.dataclass
class Packet:
    type: int
    seq: int
    payload: bytes


class Parser:
    """Stream parser with the same recovery rules as the firmware's PacketParser."""

    def __init__(self):
        self.buf = bytearray()
        self.packets = 0
        self.crc_errors = 0
        self.skipped = 0

    def feed(self, data: bytes):
        """Add bytes; returns the list of complete, CRC-valid packets found."""
        self.buf += data
        return self._parse()

    def finish(self):
        """End of stream: give up on incomplete packets and return any complete ones left."""
        out = self._parse()
        while self.buf:
            del self.buf[0]
            self.skipped += 1
            out += self._parse()
        return out

    def _parse(self):
        out = []
        buf = self.buf
        while True:
            i = buf.find(SYNC)
            if i < 0:
                keep = 1 if buf[-1:] == SYNC[:1] else 0   # a lone 0xAA at the end may be half a sync
                self.skipped += len(buf) - keep
                del buf[:len(buf) - keep]
                return out
            if i > 0:
                self.skipped += i
                del buf[:i]
            if len(buf) < HEADER:
                return out
            version, ptype, seq, length = struct.unpack_from("<BBHH", buf, 2)
            if version != VERSION or length > MAX_PAYLOAD:
                del buf[0]
                self.skipped += 1
                continue
            total = length + OVERHEAD
            if len(buf) < total:
                return out
            (crc,) = struct.unpack_from("<H", buf, HEADER + length)
            if crc16(bytes(buf[2:HEADER + length])) != crc:
                self.crc_errors += 1
                del buf[0]
                self.skipped += 1
                continue
            out.append(Packet(ptype, seq, bytes(buf[HEADER:HEADER + length])))
            self.packets += 1
            del buf[:total]


def decode_data(payload: bytes) -> dict:
    first_seq, first_t, n, flags, period, cycles = struct.unpack_from("<IIBBHI", payload, 0)
    raw = struct.unpack_from(f"<{n}h", payload, 16)
    filt = struct.unpack_from(f"<{n}h", payload, 16 + 2 * n)
    return {
        "first_seq": first_seq, "first_t_ms": first_t, "n": n, "flags": flags, "period_ms": period,
        "dsp_cycles": cycles,
        "raw": [v / TENTH_MG_PER_G for v in raw], "filtered": [v / TENTH_MG_PER_G for v in filt],
    }


def decode_stats(payload: bytes) -> dict:
    return dict(zip(STATS_FIELDS, struct.unpack("<12I", payload)))


@dataclasses.dataclass
class LinkReport:
    """Everything decoded from a data-link byte stream, plus its health."""
    t_ms: list = dataclasses.field(default_factory=list)       # per sample
    raw: list = dataclasses.field(default_factory=list)
    filtered: list = dataclasses.field(default_factory=list)
    data_packets: int = 0
    stats_packets: int = 0
    crc_errors: int = 0
    lost_packets: int = 0          # gaps in the packet sequence numbers
    sample_gaps: int = 0           # gaps in the sample sequence numbers between blocks
    gap_flags: int = 0             # blocks the firmware flagged as "samples lost before this"
    skipped_bytes: int = 0
    last_stats: dict = None
    first_sample_seq: int = None

    def healthy(self) -> bool:
        return self.crc_errors == 0 and self.lost_packets == 0 and self.sample_gaps == 0 and self.gap_flags == 0


def analyse(data: bytes) -> LinkReport:
    parser = Parser()
    packets = parser.feed(data) + parser.finish()
    rep = LinkReport(crc_errors=parser.crc_errors, skipped_bytes=parser.skipped)
    prev_pkt = None
    next_sample = None
    for p in packets:
        if prev_pkt is not None:
            rep.lost_packets += (p.seq - prev_pkt - 1) & 0xFFFF
        prev_pkt = p.seq
        if p.type == TYPE_STATS:
            rep.stats_packets += 1
            rep.last_stats = decode_stats(p.payload)
        elif p.type == TYPE_DATA:
            rep.data_packets += 1
            d = decode_data(p.payload)
            if rep.first_sample_seq is None:
                rep.first_sample_seq = d["first_seq"]
            if next_sample is not None and d["first_seq"] != next_sample:
                rep.sample_gaps += 1
            next_sample = d["first_seq"] + d["n"]
            if d["flags"] & 0x01:
                rep.gap_flags += 1
            for i in range(d["n"]):
                rep.t_ms.append(d["first_t_ms"] + i * d["period_ms"])
            rep.raw += d["raw"]
            rep.filtered += d["filtered"]
    return rep


def _free_port() -> int:
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def _connect(port: int, proc, what: str) -> socket.socket:
    for _ in range(240):
        if proc.poll() is not None:
            raise SystemExit(f"Renode exited before opening its {what} port. "
                             "Run 'renode renode/run.resc' by hand to see the error.")
        try:
            return socket.create_connection(("127.0.0.1", port), timeout=2)
        except OSError:
            time.sleep(0.25)
    proc.kill()
    raise SystemExit(f"Timed out waiting for Renode's {what} port")


def capture_with_renode(seconds: float, bin_path: str = None, elf: str = None) -> tuple:
    """Runs the firmware headless in Renode and records the data link (USART3).
    Returns (data-link bytes, ""). elf: firmware to load instead of build/target/firmware.elf;
    bin_path: also save the bytes there.

    How: Renode serves USART3 on a TCP port and its monitor on another (both picked free, so this
    works next to an open interactive session). The simulation only starts once this script is
    connected, so no packet is missed. Renode 1.16.1's UART *file* backend is avoided on purpose:
    it makes Renode's memory grow by tens of MB per simulated second.
    """
    dport, mport = _free_port(), _free_port()
    script = ((f"$bin=@{pathlib.Path(elf).resolve()}; " if elf else "")
              + "include @renode/machine.resc; include @renode/signal.resc; "
              + f'emulation CreateServerSocketTerminal {dport} "datalink" false; '
              + "connector Connect sysbus.usart3 datalink")
    proc = subprocess.Popen(["renode", "--disable-gui", "--plain", "--port", str(mport), "-e", script],
                            cwd=ROOT, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                            stderr=subprocess.STDOUT)
    try:
        data_sock = _connect(dport, proc, "data-link")
        monitor = _connect(mport, proc, "monitor")
        print(f"Running Renode headless for {seconds:g} s of simulated time...", flush=True)
        monitor.sendall(f'emulation RunFor "{seconds}"\nquit\n'.encode())
        data_sock.settimeout(1.0)
        chunks = []
        received = 0
        last_report = time.time()
        while True:
            try:
                chunk = data_sock.recv(65536)
                if not chunk:
                    break
                chunks.append(chunk)
                received += len(chunk)
            except ConnectionResetError:
                break
            except socket.timeout:
                if proc.poll() is not None:
                    break
            if time.time() - last_report > 15:
                print(f"  ... {received / 1024:.0f} kB received", flush=True)
                last_report = time.time()
        proc.wait(timeout=60)
    finally:
        if proc.poll() is None:
            proc.kill()
    data = b"".join(chunks)
    if bin_path:
        pathlib.Path(bin_path).write_bytes(data)
    return data, ""


def _selftest() -> None:
    assert crc16(b"123456789") == 0x29B1, "CRC check value"
    pkts = [encode(TYPE_DATA, s, bytes([s] * 5)) for s in range(3)]
    stream = b"\x00\xAA" + pkts[0] + pkts[1][:7] + pkts[2]     # garbage, good, truncated, good
    p = Parser()
    got = p.feed(stream) + p.finish()
    assert [x.seq for x in got] == [0, 2], got
    print("packets.py self-test OK (CRC check value 0x29B1, parser recovery)")


if __name__ == "__main__":
    _selftest()
