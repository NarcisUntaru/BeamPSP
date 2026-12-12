#!/usr/bin/env python3
"""Convert IR code databases into BeamPSP remote files (docs/remote-format.md).

  beamconv.py lirc lircd.conf [-o OUTDIR]     one .txt per remote, Pronto codes
  beamconv.py irdb codes.csv  [-o FILE.txt]   IRDB CSV -> protocol buttons

Standard library only.
"""

import argparse
import csv
import os
import re
import sys

NAME_MAX = 31          # BeamPSP name limit (without NUL)
SEQ_MAX = 256          # durations per Pronto sequence accepted by BeamPSP
PRONTO_UNIT = 0.241246  # us per Pronto frequency-code step
CARRIER_MIN, CARRIER_MAX = 20000, 60000


class ConvertError(Exception):
    """A remote or button that cannot be converted."""


# ---------------------------------------------------------------- helpers

def clean_name(name, fallback="Button"):
    """Make a string safe as a BeamPSP name: no '=' or '#', max 31 chars."""
    name = name.strip()
    if name.upper().startswith("KEY_"):
        name = name[4:]
    name = name.replace("_", " ").replace("=", "-").replace("#", "")
    name = re.sub(r"\s+", " ", name).strip()
    return (name or fallback)[:NAME_MAX]


def file_name(name):
    base = re.sub(r"[^a-z0-9]+", "_", name.lower()).strip("_")
    return (base or "remote") + ".txt"


class Signal:
    """Alternating mark/space durations in us, starting with a mark."""

    def __init__(self):
        self.us = []

    def add(self, is_mark, us):
        if us <= 0:
            return
        want_mark = len(self.us) % 2 == 0
        if self.us and want_mark != is_mark:
            self.us[-1] += us          # same level as the last one: merge
        elif not self.us and not is_mark:
            return                     # never start with a space
        else:
            self.us.append(us)

    def pulse(self, us):
        self.add(True, us)

    def space(self, us):
        self.add(False, us)

    def total(self):
        return sum(self.us)


def to_pronto(carrier, once, repeat):
    """Pronto 0000 code from two duration lists (each ends with a space)."""
    if not CARRIER_MIN <= carrier <= CARRIER_MAX:
        raise ConvertError("carrier %d Hz out of range" % carrier)
    freq = int(round(4145146 / carrier))
    period = freq * PRONTO_UNIT
    words = [0x0000, freq, len(once) // 2, len(repeat) // 2]
    for seq in (once, repeat):
        if len(seq) % 2:
            raise ConvertError("sequence must end with a space")
        if len(seq) > SEQ_MAX:
            raise ConvertError("signal longer than %d durations" % SEQ_MAX)
        # Round cumulatively so the total length of the sequence stays exact.
        elapsed_us, elapsed_cycles = 0.0, 0
        for us in seq:
            elapsed_us += us
            cycles = max(1, int(round(elapsed_us / period)) - elapsed_cycles)
            if cycles > 0xFFFF:
                raise ConvertError("duration %d us too long for Pronto" % us)
            elapsed_cycles += cycles
            words.append(cycles)
    return " ".join("%04X" % w for w in words)


def pronto_to_us(code):
    """Decode a Pronto 0000 code: (carrier, once, repeat) in us. For tests."""
    w = [int(x, 16) for x in code.split()]
    freq, n_once, n_rep = w[1], w[2], w[3]
    period = freq * PRONTO_UNIT
    us = [int(round(c * period)) for c in w[4:]]
    return round(4145146 / freq), us[:2 * n_once], us[2 * n_once:2 * (n_once + n_rep)]


# ------------------------------------------------------------------- LIRC

FLAG_SUPPORTED = {"SPACE_ENC", "CONST_LENGTH", "RC5", "SHIFT_ENC", "RC6", "RAW_CODES",
                  "REVERSE", "NO_HEAD_REP", "NO_FOOT_REP", "REPEAT_HEADER"}


def parse_number(text):
    return int(text, 0)


def parse_lircd(text):
    """Parse lircd.conf text into a list of remote dicts."""
    remotes = []
    remote = None
    section = None       # None, "codes" or "raw_codes"
    raw_button = None

    for lineno, line in enumerate(text.splitlines(), 1):
        line = line.split("#", 1)[0].strip()
        if not line:
            continue
        words = line.split()
        key = words[0].lower()

        if key == "begin" and len(words) > 1:
            what = words[1].lower()
            if what == "remote":
                remote = {"params": {}, "flags": set(), "codes": [], "raw": [], "line": lineno}
            elif what in ("codes", "raw_codes") and remote is not None:
                section = what
            continue
        if key == "end" and len(words) > 1:
            what = words[1].lower()
            if what == "remote" and remote is not None:
                remotes.append(remote)
                remote = None
            elif what in ("codes", "raw_codes"):
                section = None
                raw_button = None
            continue
        if remote is None:
            continue

        if section == "codes":
            try:
                remote["codes"].append((words[0], parse_number(words[1])))
            except (IndexError, ValueError):
                pass
        elif section == "raw_codes":
            if key == "name" and len(words) > 1:
                raw_button = (" ".join(words[1:]), [])
                remote["raw"].append(raw_button)
            elif raw_button is not None:
                raw_button[1].extend(int(w) for w in words if w.isdigit())
        else:
            if key == "flags":
                remote["flags"] = {f.strip().upper() for f in " ".join(words[1:]).split("|") if f.strip()}
            elif key == "name":
                remote["params"]["name"] = " ".join(words[1:])
            else:
                try:
                    remote["params"][key] = [parse_number(w) for w in words[1:]]
                except ValueError:
                    pass
    return remotes


def _pair(p, key):
    v = p.get(key, [])
    return (v + [0, 0])[:2]


def _one(p, key, default=0):
    v = p.get(key)
    return v[0] if v else default


def _bits_of(value, count, reverse):
    """Bits of `value`, MSB first (or LSB first with REVERSE)."""
    bits = [(value >> i) & 1 for i in range(count - 1, -1, -1)]
    return bits[::-1] if reverse else bits


def lirc_frames(remote, code):
    """(once, repeat) duration lists for one LIRC code, each ending with a gap."""
    p, flags = remote["params"], remote["flags"]
    unknown = flags - FLAG_SUPPORTED
    if unknown:
        raise ConvertError("unsupported LIRC flags: " + "|".join(sorted(unknown)))

    rc5 = "RC5" in flags or "SHIFT_ENC" in flags
    rc6 = "RC6" in flags
    reverse = "REVERSE" in flags
    const_len = "CONST_LENGTH" in flags

    header = _pair(p, "header")
    one = _pair(p, "one")
    zero = _pair(p, "zero")
    rep = _pair(p, "repeat")
    foot = _pair(p, "foot")
    plead = _one(p, "plead")
    ptrail = _one(p, "ptrail")
    gap = _one(p, "gap", 100000)
    repeat_gap = _one(p, "repeat_gap", gap)
    bits = _one(p, "bits")
    pre_bits, pre = _one(p, "pre_data_bits"), _one(p, "pre_data")
    post_bits, post = _one(p, "post_data_bits"), _one(p, "post_data")
    rc6_mask = _one(p, "rc6_mask")
    if bits <= 0:
        raise ConvertError("remote has no 'bits'")

    data_bits = (_bits_of(pre, pre_bits, reverse) + _bits_of(code, bits, reverse) +
                 _bits_of(post, post_bits, reverse))
    total_bits = len(data_bits)

    def frame(with_header):
        s = Signal()
        if with_header and (header[0] or header[1]):
            s.pulse(header[0])
            s.space(header[1])
        s.pulse(plead)
        for i, bit in enumerate(data_bits):
            if rc5:
                # Bi-phase, a one is space then pulse.
                if bit:
                    s.space(one[1]); s.pulse(one[0])
                else:
                    s.pulse(zero[0]); s.space(zero[1])
            elif rc6:
                # Bi-phase, a one is pulse then space; rc6_mask marks double bits.
                k = 2 if (rc6_mask >> (total_bits - 1 - i)) & 1 else 1
                if bit:
                    s.pulse(one[0] * k); s.space(one[1] * k)
                else:
                    s.space(zero[0] * k); s.pulse(zero[1] * k)
            else:
                pair = one if bit else zero
                s.pulse(pair[0]); s.space(pair[1])
        s.pulse(ptrail)
        if foot[0] or foot[1]:
            s.space(foot[1]); s.pulse(foot[0])
        return s

    def finish(s, g):
        if len(s.us) % 2 == 0:      # ends with a space: drop it, the gap replaces it
            extra = s.us.pop()
        else:
            extra = 0
        trailing = (g - s.total()) if const_len else g + extra
        s.us.append(max(trailing, 1000))
        return s.us

    once = finish(frame(True), gap)

    if (rep[0] or rep[1]) and not (rc5 or rc6):
        r = Signal()
        if "REPEAT_HEADER" in flags and (header[0] or header[1]):
            r.pulse(header[0]); r.space(header[1])
        r.pulse(rep[0]); r.space(rep[1])
        r.pulse(ptrail)
        repeat = finish(r, repeat_gap)
    elif "NO_HEAD_REP" in flags:
        repeat = finish(frame(False), repeat_gap)
    else:
        repeat = list(once)
    return once, repeat


def convert_lirc(text, source="lircd.conf"):
    """Returns a list of (file name, file text, report lines)."""
    results = []
    for remote in parse_lircd(text):
        p = remote["params"]
        rname = p.get("name", "remote")
        carrier = _one(p, "frequency", 38000)
        lines, report = [], []
        buttons = 0

        try:
            if remote["raw"] or "RAW_CODES" in remote["flags"]:
                gap = _one(p, "gap", 100000)
                for bname, durs in remote["raw"]:
                    try:
                        seq = list(durs)
                        if len(seq) % 2:
                            seq.append(gap)
                        lines.append("%s = pronto %s" % (clean_name(bname), to_pronto(carrier, seq, [])))
                        buttons += 1
                    except ConvertError as e:
                        report.append("skipped %s: %s" % (bname, e))
            else:
                for bname, code in remote["codes"]:
                    try:
                        once, repeat = lirc_frames(remote, code)
                        lines.append("%s = pronto %s" % (clean_name(bname), to_pronto(carrier, once, repeat)))
                        buttons += 1
                    except ConvertError as e:
                        report.append("skipped %s: %s" % (bname, e))
                        if "flags" in str(e) or "bits" in str(e):
                            break
        except ConvertError as e:
            report.append("skipped remote: %s" % e)

        report.insert(0, "remote '%s': %d button(s)" % (rname, buttons))
        if buttons == 0:
            results.append((None, None, report))
            continue
        out = [
            "# Converted from LIRC by tools/beamconv.py",
            "# Source: %s, remote '%s'" % (os.path.basename(source), rname),
            "# RC5/RC6 toggle bits are not alternated.",
            "",
            "name     = %s" % clean_name(rname, "LIRC remote"),
            "protocol = raw",
            "",
            "[buttons]",
        ] + lines
        results.append((file_name(rname), "\n".join(out) + "\n", report))
    return results


# ------------------------------------------------------------------- IRDB

def _irdb_button(protocol, device, subdevice, function):
    """Map one IRDB row to (protocol, address, command) or raise ConvertError."""
    p = protocol.strip().lower().replace("-", "").replace("_", "")
    if device < 0 or function < 0:
        raise ConvertError("negative device or function")
    if p in ("nec", "nec1", "nec2"):
        if subdevice < 0 or subdevice == (~device & 0xFF):
            return "nec", device, function
        return "necx", device | (subdevice << 8), function
    if p in ("necx1", "necx2", "samsung32", "samsung"):
        if subdevice >= 0 and subdevice != device:
            raise ConvertError("Samsung/NECx with subdevice != device not supported")
        return "samsung32", device, function
    if p in ("sony12", "sony15"):
        return p, device, function
    if p == "sony20":
        return "sony20", device | (max(subdevice, 0) << 5), function
    if p in ("rc5", "rc6"):
        return p, device, function
    raise ConvertError("protocol '%s' not supported" % protocol)


LIMITS = {"nec": (0xFF, 0xFF), "necx": (0xFFFF, 0xFF), "samsung32": (0xFF, 0xFF),
          "sony12": (0x1F, 0x7F), "sony15": (0xFF, 0x7F), "sony20": (0x1FFF, 0x7F),
          "rc5": (0x1F, 0x7F), "rc6": (0xFF, 0xFF)}


def convert_irdb(text, name="IRDB remote", source="codes.csv"):
    """Returns (file text or None, report lines)."""
    reader = csv.DictReader(text.splitlines())
    lines, report = [], []
    for row in reader:
        try:
            fname = row.get("functionname") or "Button"
            proto, addr, cmd = _irdb_button(
                row.get("protocol", ""), int(row.get("device", "-1")),
                int(row.get("subdevice", "-1") or -1), int(row.get("function", "-1")))
            max_a, max_c = LIMITS[proto]
            if addr > max_a or cmd > max_c:
                raise ConvertError("value out of range for %s" % proto)
            lines.append("%s = %s 0x%X 0x%X" % (clean_name(fname), proto, addr, cmd))
        except (ConvertError, ValueError) as e:
            report.append("skipped %s: %s" % (row.get("functionname", "?"), e))

    report.insert(0, "IRDB '%s': %d button(s)" % (name, len(lines)))
    if not lines:
        return None, report
    first = lines[0].split("=", 1)[1].split()
    out = [
        "# Converted from IRDB by tools/beamconv.py",
        "# Source: %s" % os.path.basename(source),
        "",
        "name     = %s" % clean_name(name, "IRDB remote"),
        "protocol = %s" % first[0],
        "address  = %s" % first[1],
        "",
        "[buttons]",
    ] + lines
    return "\n".join(out) + "\n", report


# -------------------------------------------------------------------- CLI

def main(argv=None):
    ap = argparse.ArgumentParser(description="Convert IR codes to BeamPSP remote files.")
    sub = ap.add_subparsers(dest="cmd", required=True)
    a = sub.add_parser("lirc", help="lircd.conf -> one .txt per remote")
    a.add_argument("input")
    a.add_argument("-o", "--outdir", default=".")
    b = sub.add_parser("irdb", help="IRDB CSV -> .txt")
    b.add_argument("input")
    b.add_argument("-o", "--output")
    b.add_argument("--name", help="remote name (default: file name)")
    args = ap.parse_args(argv)

    with open(args.input, encoding="utf-8", errors="replace") as f:
        text = f.read()

    status = 0
    if args.cmd == "lirc":
        os.makedirs(args.outdir, exist_ok=True)
        results = convert_lirc(text, args.input)
        if not results:
            print("no 'begin remote' found", file=sys.stderr)
            return 1
        for fname, body, report in results:
            for line in report:
                print(line, file=sys.stderr)
            if fname:
                path = os.path.join(args.outdir, fname)
                with open(path, "w", encoding="ascii", errors="replace") as f:
                    f.write(body)
                print("  -> " + path, file=sys.stderr)
            else:
                status = 1
    else:
        name = args.name or os.path.splitext(os.path.basename(args.input))[0]
        body, report = convert_irdb(text, name, args.input)
        for line in report:
            print(line, file=sys.stderr)
        if body is None:
            return 1
        out = args.output or file_name(name)
        with open(out, "w", encoding="ascii", errors="replace") as f:
            f.write(body)
        print("  -> " + out, file=sys.stderr)
    return status


if __name__ == "__main__":
    sys.exit(main())
