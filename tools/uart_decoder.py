#!/usr/bin/env python3
"""Live decoder for the firmware's binary data link (USART3), with an optional live plot.

Sources:
    python3 tools/uart_decoder.py                      # TCP from Renode (run.resc serves port 3456)
    python3 tools/uart_decoder.py --plot               # same, plus a live plot of raw vs. filtered
    python3 tools/uart_decoder.py --serial /dev/ttyUSB0 --baud 115200   # real hardware (needs pyserial)
    python3 tools/uart_decoder.py --file link.bin      # a saved capture

Link test (runs Renode headless, decodes everything, PASS/FAIL):
    python3 tools/uart_decoder.py --run 60             # 60 s of simulated time
    python3 tools/uart_decoder.py --run 600            # the 10-minute soak test
    python3 tools/uart_decoder.py --run 10 --elf build/demo-crc/firmware.elf   # fault-injection build

Live mode prints one line per second: packets, bytes, CRC errors, lost packets (gaps in the packet
sequence numbers), sample gaps, the latest values, and the firmware's own counters from its Stats
packets. Use --save FILE to also record the raw bytes for later (--file) analysis.
"""
import argparse
import socket
import sys
import time

import packets


class Monitor:
    """Decodes a stream incrementally and keeps running totals."""

    def __init__(self):
        self.parser = packets.Parser()
        self.data_packets = 0
        self.stats_packets = 0
        self.lost_packets = 0
        self.sample_gaps = 0
        self.bytes = 0
        self.prev_seq = None
        self.next_sample = None
        self.last = None
        self.fw_stats = None
        self.t_ms = []
        self.raw = []
        self.filtered = []

    def feed(self, data: bytes, keep: int = 2500):
        self.bytes += len(data)
        for p in self.parser.feed(data):
            if self.prev_seq is not None:
                self.lost_packets += (p.seq - self.prev_seq - 1) & 0xFFFF
            self.prev_seq = p.seq
            if p.type == packets.TYPE_STATS:
                self.stats_packets += 1
                self.fw_stats = packets.decode_stats(p.payload)
            elif p.type == packets.TYPE_DATA:
                self.data_packets += 1
                d = packets.decode_data(p.payload)
                if self.next_sample is not None and d["first_seq"] != self.next_sample:
                    self.sample_gaps += 1
                self.next_sample = d["first_seq"] + d["n"]
                self.last = d
                self.t_ms += [d["first_t_ms"] + i * d["period_ms"] for i in range(d["n"])]
                self.raw += d["raw"]
                self.filtered += d["filtered"]
                del self.t_ms[:-keep], self.raw[:-keep], self.filtered[:-keep]

    def line(self) -> str:
        s = (f"pkts {self.data_packets + self.stats_packets:6d} | bytes {self.bytes:8d} | "
             f"CRC errors {self.parser.crc_errors} | lost {self.lost_packets} | sample gaps {self.sample_gaps}")
        if self.last:
            s += f" | t={self.last['first_t_ms']} ms raw {self.last['raw'][-1]:+.4f} g filt {self.last['filtered'][-1]:+.4f} g"
        if self.fw_stats:
            f = self.fw_stats
            s += (f" | fw: {f['samples']} samples, {f['read_errors']} read err, {f['tx_dropped']} tx dropped, "
                  f"heap {f['heap_free']} B")
        return s


def open_source(args):
    """Returns a function that reads the next chunk of bytes (b'' at end of stream)."""
    if args.file:
        data = open(args.file, "rb").read()
        chunks = [data[i:i + 4096] for i in range(0, len(data), 4096)]
        return lambda: chunks.pop(0) if chunks else b""
    if args.serial:
        try:
            import serial
        except ImportError:
            sys.exit("--serial needs pyserial: pip install pyserial")
        port = serial.Serial(args.serial, args.baud, timeout=0.2)
        return lambda: port.read(4096) or None
    host, _, port = args.tcp.partition(":")
    for attempt in range(30):
        try:
            sock = socket.create_connection((host, int(port)), timeout=2)
            break
        except OSError:
            if attempt == 0:
                print(f"Waiting for {args.tcp} (start Renode with: renode renode/run.resc, then type start)...")
            time.sleep(1)
    else:
        sys.exit(f"Could not connect to {args.tcp}")
    sock.settimeout(0.2)

    def read():
        try:
            return sock.recv(4096)   # b'' means the connection closed
        except socket.timeout:
            return None              # nothing yet
    return read


def run_link_test(seconds: float, save: str = None, elf: str = None) -> int:
    data, _console = packets.capture_with_renode(seconds, save, elf)
    rep = packets.analyse(data)
    st = rep.last_stats or {}
    expected_blocks = int(seconds * 500 / 32) - 2
    print(f"Decoded         : {rep.data_packets} data + {rep.stats_packets} stats packets from {len(data)} bytes")
    print(f"Link            : {rep.crc_errors} CRC errors, {rep.lost_packets} lost packets, "
          f"{rep.skipped_bytes} bytes skipped")
    print(f"Samples         : {len(rep.raw)} received, {rep.sample_gaps} gaps between packets, "
          f"{rep.gap_flags} blocks flagged as following lost samples")
    if st:
        print(f"Firmware counters (last Stats packet, t={st['uptime_ms']} ms): {st['samples']} samples, "
              f"{st['read_errors']} read errors, {st['dropped_samples']} dropped samples, "
              f"{st['dropped_blocks']} dropped blocks, {st['tx_packets']} packets sent, {st['tx_dropped']} tx dropped")
    ok = (rep.healthy() and rep.data_packets >= expected_blocks and st
          and st["read_errors"] == 0 and st["dropped_samples"] == 0 and st["dropped_blocks"] == 0
          and st["tx_dropped"] == 0)
    print("PASS" if ok else "FAIL")
    return 0 if ok else 1


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    src = ap.add_mutually_exclusive_group()
    src.add_argument("--tcp", default="localhost:3456", help="host:port of Renode's data-link socket")
    src.add_argument("--serial", help="serial port of real hardware, e.g. /dev/ttyUSB0")
    src.add_argument("--file", help="decode a saved capture")
    src.add_argument("--run", type=float, metavar="SECONDS", help="run Renode headless and test the link")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--save", help="also write the raw bytes to this file")
    ap.add_argument("--plot", action="store_true", help="live plot of the last 2 s (needs matplotlib)")
    ap.add_argument("--duration", type=float, help="stop after this many seconds (live mode)")
    ap.add_argument("--elf", help="with --run: firmware file to load instead of build/target/firmware.elf")
    args = ap.parse_args()

    if args.run:
        return run_link_test(args.run, args.save, args.elf)

    read = open_source(args)
    mon = Monitor()
    saved = open(args.save, "wb") if args.save else None

    plot = None
    if args.plot:
        import matplotlib.pyplot as plt
        plt.ion()
        fig, ax = plt.subplots(figsize=(10, 4.5))
        (l_raw,) = ax.plot([], [], lw=0.8, color="0.5", label="raw")
        (l_filt,) = ax.plot([], [], lw=1.5, color="tab:red", label="filtered (1-30 Hz)")
        ax.set_xlabel("firmware time (ms)")
        ax.set_ylabel("acceleration Z (g)")
        ax.legend(loc="upper right")
        plot = (plt, fig, ax, l_raw, l_filt)

    start = last_print = time.time()
    try:
        while True:
            chunk = read()
            if chunk == b"":
                break
            if chunk:
                if saved:
                    saved.write(chunk)
                mon.feed(chunk)
            now = time.time()
            if now - last_print >= 1.0:
                print(mon.line(), flush=True)
                last_print = now
                if plot and mon.t_ms:
                    plt, fig, ax, l_raw, l_filt = plot
                    t = mon.t_ms[-1000:]
                    l_raw.set_data(t, mon.raw[-1000:])
                    l_filt.set_data(t, mon.filtered[-1000:])
                    ax.relim()
                    ax.autoscale_view()
                    fig.canvas.draw_idle()
                    plt.pause(0.01)
            if args.duration and now - start >= args.duration:
                break
    except KeyboardInterrupt:
        pass
    for p in mon.parser.finish():   # count anything left in the buffer
        pass
    print(mon.line())
    if saved:
        saved.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
