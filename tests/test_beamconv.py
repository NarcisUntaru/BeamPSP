"""Unit tests for tools/beamconv.py (run: python3 -I tests/test_beamconv.py)."""

import contextlib
import importlib.util
import io
import os
import sys
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FIX = os.path.join(ROOT, "tests", "fixtures", "import")

_spec = importlib.util.spec_from_file_location("beamconv", os.path.join(ROOT, "tools", "beamconv.py"))
bc = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(bc)


def read(name):
    with open(os.path.join(FIX, name), encoding="utf-8") as f:
        return f.read()


def buttons(body):
    """{name: value} for the [buttons] section of a BeamPSP file."""
    out, on = {}, False
    for line in body.splitlines():
        if line.strip() == "[buttons]":
            on = True
        elif on and "=" in line:
            k, v = line.split("=", 1)
            out[k.strip()] = v.strip()
    return out


def near(a, b, tol=40):
    return abs(a - b) <= tol


def decode_pulse_distance(us, hdr, bit_mark, one_space):
    """LSB-first bytes of a pulse-distance frame (Samsung/NEC style)."""
    assert near(us[0], hdr[0]) and near(us[1], hdr[1]), us[:2]
    out = [0, 0, 0, 0]
    for i in range(32):
        assert near(us[2 + 2 * i], bit_mark)
        if near(us[3 + 2 * i], one_space):
            out[i // 8] |= 1 << (i % 8)
    return out


class Pronto(unittest.TestCase):
    def test_round_trip(self):
        code = bc.to_pronto(38000, [9000, 4500, 560, 40000], [9000, 2250, 560, 96000])
        self.assertTrue(code.startswith("0000 006D 0002 0002"))
        carrier, once, rep = bc.pronto_to_us(code)
        self.assertEqual(carrier, 38029)
        want_once, want_rep = [9000, 4500, 560, 40000], [9000, 2250, 560, 96000]
        # Cumulative rounding: each duration within one carrier cycle (26.3 us),
        # each sequence's total within half a cycle.
        for a, b in zip(once + rep, want_once + want_rep):
            self.assertTrue(near(a, b, 27), (a, b))
        self.assertTrue(near(sum(once), sum(want_once), 14))
        self.assertTrue(near(sum(rep), sum(want_rep), 14))

    def test_errors(self):
        with self.assertRaises(bc.ConvertError):
            bc.to_pronto(10000, [100, 100], [])
        with self.assertRaises(bc.ConvertError):
            bc.to_pronto(38000, [100], [])
        with self.assertRaises(bc.ConvertError):
            bc.to_pronto(38000, [100, 100] * 200, [])


class Lirc(unittest.TestCase):
    def test_samsung(self):
        res = bc.convert_lirc(read("samsung.lircd.conf"))
        self.assertEqual(len(res), 1)
        fname, body, report = res[0]
        self.assertEqual(fname, "samsung_tv.txt")
        self.assertIn("name     = Samsung TV", body)
        b = buttons(body)
        self.assertEqual(set(b), {"POWER", "VOLUMEUP"})
        carrier, once, rep = bc.pronto_to_us(b["POWER"].split(None, 1)[1])
        self.assertEqual(carrier, 38029)
        self.assertEqual(decode_pulse_distance(once, (4500, 4500), 560, 1690), [0x07, 0x07, 0x02, 0xFD])
        self.assertTrue(near(sum(once), 108000, 100))     # CONST_LENGTH
        self.assertEqual(once, rep)                          # no repeat code: full frame
        _, once, _ = bc.pronto_to_us(buttons(body)["VOLUMEUP"].split(None, 1)[1])
        self.assertEqual(decode_pulse_distance(once, (4500, 4500), 560, 1690)[2], 0x07)

    def test_nec_repeat_and_unsupported_remote(self):
        res = bc.convert_lirc(read("lg_nec.lircd.conf"))
        self.assertEqual(len(res), 2)
        fname, body, _ = res[0]
        _, once, rep = bc.pronto_to_us(buttons(body)["POWER"].split(None, 1)[1])
        self.assertEqual(decode_pulse_distance(once, (9000, 4500), 560, 1690), [0x04, 0xFB, 0x08, 0xF7])
        self.assertEqual(len(rep), 4)                        # repeat code: mark, space, mark, gap
        self.assertTrue(near(rep[0], 9000) and near(rep[1], 2250) and near(rep[2], 560))
        self.assertTrue(near(sum(rep), 108000, 100))
        weird = res[1]
        self.assertIsNone(weird[0])
        self.assertTrue(any("XMP" in line for line in weird[2]))

    def test_rc5(self):
        fname, body, _ = bc.convert_lirc(read("philips_rc5.lircd.conf"))[0]
        carrier, once, _ = bc.pronto_to_us(buttons(body)["POWER"].split(None, 1)[1])
        self.assertTrue(abs(carrier - 36000) < 200)
        # Expand to 889 us half-bits (leading space of the start bit is implicit).
        levels = [0]
        for i, us in enumerate(once[:-1]):
            levels += [i % 2 == 0] * int(round(us / 889))
        if len(levels) % 2:
            levels.append(False)
        word = 0
        for i in range(0, len(levels), 2):
            self.assertNotEqual(levels[i], levels[i + 1])
            word = (word << 1) | int(bool(levels[i + 1]))
        # start 1, field 1, toggle 0, address 0, command 0x0C
        self.assertEqual(word, (1 << 13) | (1 << 12) | 0x0C)

    def test_raw_codes(self):
        fname, body, _ = bc.convert_lirc(read("raw.lircd.conf"))[0]
        b = buttons(body)
        _, once, rep = bc.pronto_to_us(b["LIGHT ON"].split(None, 1)[1])
        self.assertEqual(len(once), 8)                       # odd count + gap
        self.assertTrue(near(once[-1], 50000, 30))
        self.assertEqual(rep, [])
        _, once, _ = bc.pronto_to_us(b["LIGHT OFF"].split(None, 1)[1])
        self.assertTrue(near(once[-1], 20000, 30))           # even count: kept as is


class Irdb(unittest.TestCase):
    def test_mapping(self):
        body, report = bc.convert_irdb(read("irdb.csv"), "My TV")
        b = buttons(body)
        self.assertEqual(b["Power"], "nec 0x4 0x8")
        self.assertEqual(b["Vol Up"], "nec 0x4 0x2")         # subdevice = ~device
        self.assertEqual(b["Ext"], "necx 0x104 0x3")
        self.assertEqual(b["Sony Power"], "sony12 0x1 0x15")
        self.assertEqual(b["Philips Power"], "rc5 0x0 0xC")
        self.assertEqual(b["Samsung Power"], "samsung32 0x7 0x2")
        self.assertNotIn("Weird", b)
        self.assertNotIn("Too big", b)
        self.assertTrue(any("Denon" in line for line in report))
        self.assertIn("protocol = nec", body)


class Cli(unittest.TestCase):
    def test_writes_files(self):
        with tempfile.TemporaryDirectory() as d, contextlib.redirect_stderr(io.StringIO()):
            self.assertEqual(bc.main(["lirc", os.path.join(FIX, "samsung.lircd.conf"), "-o", d]), 0)
            self.assertTrue(os.path.exists(os.path.join(d, "samsung_tv.txt")))
            out = os.path.join(d, "x.txt")
            self.assertEqual(bc.main(["irdb", os.path.join(FIX, "irdb.csv"), "-o", out]), 0)
            self.assertTrue(os.path.exists(out))


if __name__ == "__main__":
    unittest.main(argv=sys.argv[:1], verbosity=1)
