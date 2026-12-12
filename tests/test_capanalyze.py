"""Unit tests for tools/capanalyze.py (run: python3 -I tests/test_capanalyze.py)."""

import argparse
import importlib.util
import io
import os
import struct
import sys
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
_spec = importlib.util.spec_from_file_location("capanalyze", os.path.join(ROOT, "tools", "capanalyze.py"))
ca = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(ca)


def samsung(address, command):
    durs = [4500, 4500]
    for b in (address, address, command, ~command & 0xFF):
        for i in range(8):
            durs += [560, 1690 if (b >> i) & 1 else 560]
    return durs + [560]


def simulate(durs, carrier, baud, start_us=0):
    """Same receiver model as tests/test_capture.c (no jitter)."""
    period, byte = 1e6 / carrier, 10e6 / baud
    now, busy, events = float(start_us), -1.0, []
    for i, d in enumerate(durs):
        end = now + d
        if i % 2 == 0:
            p = now
            while p < end:
                if p >= busy:
                    busy = p + byte
                    events.append((int(busy), ca.predict_byte(period, baud)))
                p += period
        now = end
    return events


def capture_bytes(events, baud, mode=1, data_flags=0):
    hdr = struct.pack("<10I", ca.MAGIC, 1, mode, baud, 3000000, len(events), 0, 12345,
                      3000000, 3000100)
    return hdr + b"".join(struct.pack("<II", t, d | data_flags) for t, d in events)


class CapAnalyzeTest(unittest.TestCase):
    def test_read_and_rebuild(self):
        sig = samsung(0x07, 0x02)
        ev = simulate(sig, 38000, 115200, 5000) + simulate(sig, 38000, 115200, 113000)
        hdr, events = ca.read_capture(capture_bytes(ev, 115200))
        self.assertEqual(hdr["baud"], 115200)
        self.assertEqual(len(events), len(ev))
        sigs = ca.signals(events, 115200)
        self.assertEqual(len(sigs), 2)
        durs = sigs[0][1]
        self.assertEqual(len(durs), len(sig))
        for got, want in zip(durs, sig):
            self.assertLessEqual(abs(got - want), 70)

    def test_carrier(self):
        for carrier in (30000, 36000, 38000, 40000, 56000):
            ev = simulate(samsung(0x07, 0x02), carrier, 115200)
            self.assertAlmostEqual(ca.estimate_carrier(ev, 115200), carrier, delta=carrier / 100)
        self.assertEqual(ca.estimate_carrier([(0, 0)] * 5, 115200), 0)

    def test_clusters(self):
        marks = [540, 560, 590, 4480]
        self.assertEqual([c for _, c in ca.clusters(marks)], [3, 1])

    def test_bad_files(self):
        with self.assertRaises(ca.CaptureError):
            ca.read_capture(b"\0" * 10)
        with self.assertRaises(ca.CaptureError):
            ca.read_capture(struct.pack("<10I", 1, 1, 0, 0, 0, 0, 0, 0, 0, 0))

    def test_report(self):
        ev = simulate(samsung(0x07, 0x02), 38000, 115200, 1000)
        with tempfile.TemporaryDirectory() as tmp:
            path = os.path.join(tmp, "capture_01.bin")
            with open(path, "wb") as f:
                f.write(capture_bytes(ev, 115200))
            out = io.StringIO()
            args = argparse.Namespace(
                carrier=0, gap=0, end_gap=20000, max_signals=5, histogram=True, bucket=50)
            ca.report(path, args, out)
            text = out.getvalue()
            self.assertIn("1 signal(s)", text)
            self.assertIn("67 durations", text)
            self.assertIn("pronto: 0000 006D", text)
            self.assertIn("Signal 1 = raw 38000", text)
            self.assertIn("histogram", text)
            self.assertIn("carrier estimate: 38.0 kHz", text)


if __name__ == "__main__":
    unittest.main()
