#!/usr/bin/env python3
"""Analyse learn-mode captures (capture_NN.bin) written by BeamPSP.

Usage:
    python3 tools/capanalyze.py build/captures/*/capture_*.bin [options]

Shows the capture header, UART errors, the timer calibration, every signal
rebuilt from the byte arrival times (same method as src/ir/capture.c), a
histogram of the durations and a Pronto code / raw button line per signal.
"""

import argparse
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import beamconv  # noqa: E402

MAGIC = 0x50414342  # "BCAP"
HEADER_WORDS = 10
MODES = {0: "driver", 1: "direct", 2: "direct, irq off"}
ERROR_NAMES = ("FE", "PE", "BE", "OE")


class CaptureError(Exception):
    pass


def read_capture(data):
    """Parse a capture file: (header dict, [(t_us, data), ...])."""
    if len(data) < HEADER_WORDS * 4:
        raise CaptureError("file too short")
    words = struct.unpack_from("<%dI" % HEADER_WORDS, data)
    if words[0] != MAGIC:
        raise CaptureError("not a BeamPSP capture (bad magic)")
    if words[1] != 1:
        raise CaptureError("unsupported version %d" % words[1])
    hdr = dict(zip(("magic", "version", "mode", "baud", "duration_us", "count", "dropped",
                    "polls", "timer_us", "systime_us"), words))
    body = data[HEADER_WORDS * 4:]
    count = min(hdr["count"], len(body) // 8)
    events = [struct.unpack_from("<II", body, i * 8) for i in range(count)]
    return hdr, events


def byte_us(baud):
    return (10 * 1000000 + baud // 2) // baud if baud > 0 else 0


def signals(events, baud, max_gap_us=0, end_gap_us=20000):
    """Split events into signals; each is (start_us, [mark, space, ..., mark])."""
    b = byte_us(baud)
    if max_gap_us <= 0:
        max_gap_us = b * 3 // 2 + 40
    out = []
    i = 0
    while i < len(events):
        start = first = last = events[i][0]
        durs = []
        i += 1
        while True:
            gap = events[i][0] - last if i < len(events) else None
            if gap is not None and gap <= max_gap_us:
                last = events[i][0]
                i += 1
                continue
            durs.append(last - first + b // 2)
            if gap is None or gap > end_gap_us:
                break
            durs.append(gap - b // 2)
            first = last = events[i][0]
            i += 1
        out.append((start, durs))
    return out


def predict_byte(period_us, baud):
    """Byte the UART reads for a start pulse plus pulses every period_us."""
    bit_us = 1e6 / baud
    byte = 0xFF
    k = 1
    while k * period_us < 9 * bit_us:
        bit = int(k * period_us / bit_us)
        if 1 <= bit <= 8:
            byte &= ~(1 << (bit - 1))
        k += 1
    return byte


def estimate_carrier(events, baud, lo=30000, hi=60000):
    """Carrier from back-to-back byte intervals (see src/ir/capture.c). 0 = unknown."""
    byte = 10e6 / baud
    iv = [b[0] - a[0] for a, b in zip(events, events[1:])]
    iv = [d for d in iv if byte * 0.95 <= d < byte + 1e6 / lo + 2]
    if len(iv) < 8:
        return 0
    median = sorted(iv)[len(iv) // 2]
    close = [d for d in iv if abs(d - median) <= 2]
    if len(close) < len(iv) // 2:
        return 0
    interval = sum(close) / len(close)
    counts = {}
    for a, b in zip(events, events[1:]):
        if abs(b[0] - a[0] - median) <= 2:
            counts[b[1] & 0xFF] = counts.get(b[1] & 0xFF, 0) + 1
    common = max(sorted(counts), key=lambda k: counts[k]) if counts else None
    best, best_key = 0, None
    for m in range(1, 9):
        period = interval / m
        carrier = 1e6 / period
        if not lo * 0.97 <= carrier <= hi * 1.03:
            continue
        if (m - 1) * period >= byte + 1 or m * period < byte - 1:
            continue
        key = (predict_byte(period, baud) == common, -abs(carrier - 38000))
        if best_key is None or key > best_key:
            best, best_key = carrier, key
    return int(best / 100 + 0.5) * 100 if best else 0


def histogram(values, bucket=50):
    """[(bucket_start, count)] sorted by bucket."""
    hist = {}
    for v in values:
        k = v // bucket * bucket
        hist[k] = hist.get(k, 0) + 1
    return sorted(hist.items())


def clusters(values, tolerance=0.2):
    """Group close durations: [(mean, count)], sorted by mean."""
    groups = []
    for v in sorted(values):
        if groups and v <= groups[-1][0] * (1 + tolerance) + 60:
            groups[-1].append(v)
        else:
            groups.append([v])
    return [(sum(g) // len(g), len(g)) for g in groups]


def raw_line(name, durs, carrier):
    return "%s = raw %d %s" % (name, carrier, " ".join(str(max(1, d)) for d in durs))


def pronto(durs, carrier, gap_us=40000):
    once = list(durs) + [gap_us] if len(durs) % 2 else list(durs)
    return beamconv.to_pronto(carrier, once, [])


def report(path, args, out):
    with open(path, "rb") as f:
        hdr, events = read_capture(f.read())
    w = out.write
    w("== %s\n" % path)
    w("mode %s, baud %d, %d ms, %d events (%d dropped), %d polls\n" % (
        MODES.get(hdr["mode"], "?"), hdr["baud"], hdr["duration_us"] // 1000,
        len(events), hdr["dropped"], hdr["polls"]))
    if hdr["systime_us"]:
        w("timer %d us vs systime %d us (ratio %.4f)\n" % (
            hdr["timer_us"], hdr["systime_us"], hdr["timer_us"] / hdr["systime_us"]))
    errs = [sum(1 for _, d in events if d & (0x100 << k)) for k in range(4)]
    w("errors: %s\n" % "  ".join("%s %d" % (n, c) for n, c in zip(ERROR_NAMES, errs)))
    if events:
        values = {}
        for _, d in events:
            values[d & 0xFF] = values.get(d & 0xFF, 0) + 1
        top = sorted(values.items(), key=lambda kv: -kv[1])[:8]
        w("byte values: %s\n" % "  ".join("%02X x%d" % kv for kv in top))

    carrier = estimate_carrier(events, hdr["baud"]) if hdr["mode"] != 0 else 0
    w("carrier estimate: %s\n" % ("%.1f kHz" % (carrier / 1000) if carrier else "unknown"))
    if args.carrier == 0:
        args.carrier = carrier or 38000
    sigs = signals(events, hdr["baud"], args.gap, args.end_gap)
    w("%d signal(s)\n" % len(sigs))
    for n, (start, durs) in enumerate(sigs[:args.max_signals]):
        w("\n-- signal %d at %.1f ms: %d durations\n" % (n + 1, start / 1000, len(durs)))
        for i in range(0, len(durs), 12):
            w("  " + " ".join("%6d" % d for d in durs[i:i + 12]) + "\n")
        if len(durs) >= 3:
            w("  marks:  %s\n" % "  ".join("%d x%d" % c for c in clusters(durs[0::2])))
            w("  spaces: %s\n" % "  ".join("%d x%d" % c for c in clusters(durs[1::2])))
            if len(durs) <= beamconv.SEQ_MAX:
                w("  pronto: %s\n" % pronto(durs, args.carrier))
                w("  %s\n" % raw_line("Signal %d" % (n + 1), durs, args.carrier))
    if args.histogram:
        all_durs = [d for _, ds in sigs for d in ds]
        w("\nhistogram (%d us buckets):\n" % args.bucket)
        for k, c in histogram(all_durs, args.bucket):
            w("  %6d  %s %d\n" % (k, "#" * min(c, 60), c))


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("files", nargs="+")
    ap.add_argument("--carrier", type=int, default=0,
                    help="carrier for raw/Pronto output (0 = estimate, else 38000)")
    ap.add_argument("--gap", type=int, default=0, help="max gap inside a mark (us), 0 = auto")
    ap.add_argument("--end-gap", type=int, default=20000, help="space that ends a signal (us)")
    ap.add_argument("--max-signals", type=int, default=5)
    ap.add_argument("--histogram", action="store_true")
    ap.add_argument("--bucket", type=int, default=50)
    args = ap.parse_args(argv)
    status = 0
    for path in args.files:
        try:
            report(path, args, sys.stdout)
        except (OSError, CaptureError, beamconv.ConvertError) as e:
            print("%s: %s" % (path, e), file=sys.stderr)
            status = 1
    return status


if __name__ == "__main__":
    sys.exit(main())
