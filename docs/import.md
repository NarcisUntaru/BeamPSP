# Importing IR codes

BeamPSP reads its own remote files (see [remote-format.md](remote-format.md)).
Codes from other sources can be used in three ways.

## Pronto HEX

Paste Pronto codes straight into a remote file:

```ini
name     = My TV
protocol = raw

[buttons]
Power = pronto 0000 006D 0022 0002 0156 00AB 0016 0015 ...
```

Types `0000` (learned), `5000` (RC5) and `5001` (RC6) are supported.

## LIRC (`lircd.conf`)

Convert on a computer with Python 3:

```sh
python3 tools/beamconv.py lirc lircd.conf -o remotes/
```

Each `begin remote` block becomes one `.txt` file whose buttons are Pronto
codes. Supported encodings: pulse-distance (`SPACE_ENC`, the default), `RC5`
/ `SHIFT_ENC`, `RC6`, `RAW_CODES`, with `header`, `one`, `zero`, `plead`,
`ptrail`, `foot`, `pre_data`, `post_data`, `REVERSE`, `CONST_LENGTH`,
`gap`, `repeat_gap`, `repeat` (repeat codes), `NO_HEAD_REP`,
`REPEAT_HEADER`, `rc6_mask` and `frequency`.

Not supported (the remote is skipped with a message): `RCMM`, `XMP`,
`GRUNDIG`, `BO`, `SERIAL` and other exotic flags. RC5/RC6 toggle bits are
not alternated in converted files.

## IRDB CSV

Files from the IRDB database (`functionname,protocol,device,subdevice,function`):

```sh
python3 tools/beamconv.py irdb codes.csv --name "My TV" -o remotes/my_tv.txt
```

| IRDB protocol           | BeamPSP protocol |
|-------------------------|------------------|
| `NEC1`, `NEC`, `NEC2`   | `nec` (or `necx` when subdevice is not ~device) |
| `NECx1`, `NECx2`, `Samsung32` | `samsung32` (subdevice must equal device) |
| `Sony12`, `Sony15`, `Sony20` | `sony12`, `sony15`, `sony20` |
| `RC5`, `RC6`            | `rc5`, `rc6` |

Other protocols are skipped with a message.

Copy the resulting `.txt` files to `PSP/GAME/BeamPSP/remotes/` on the
memory stick.
