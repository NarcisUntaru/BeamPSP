# BeamPSP

A universal TV remote for the **PSP-1000**, using its built-in infrared port.

![Remote list](docs/images/remotes.png) ![Samsung remote](docs/images/remote.png)

BeamPSP turns the IrDA port on top of the PSP-1000 into a consumer IR
transmitter. It generates the 36–56 kHz carrier in software and sends the
usual TV remote protocols. Remotes are plain text files on the memory
stick, so you can add your own devices.

## Features

- **Remote-style layout**: power, number pad, D-pad with OK, VOL/CH rockers,
  colour and media keys. The layout is built automatically from the
  button names; buttons it does not recognise go on extra pages.
- **Protocols**: `samsung32`, `nec`, `necx`, `sony12/15/20`, `rc5`, `rc6`,
  raw timings and Pronto HEX ([format](docs/remote-format.md#protocols)).
- **Hold to repeat**: hold ✕ and the button keeps repeating (volume,
  channel), the way a real remote does.
- **Learn mode (experimental)**: capture a button from a real remote and
  save it ([details](docs/learn.md)).
- **Settings**: IR pulse width, extra repeats, carrier override, open the
  last remote on start. Saved to `settings.txt`.
- **Import tools**: convert LIRC `lircd.conf` files and IRDB CSV files to
  BeamPSP remotes ([docs/import.md](docs/import.md)).
- **Sleep support**: the IR port is closed when the PSP goes to sleep and
  reopened on resume.

Tested on a Samsung TV. The other protocols are implemented and unit
tested, but have not been tried on real devices yet; reports are welcome.

## Requirements

- **PSP-1000**. It is the only model with an IR port: the PSP-2000, 3000, Go
  and Street have none.
- Custom firmware **ARK-4 or ARK-5** (tested on 6.61). BeamPSP sets the IR
  UART to non-standard baud rates through ARK's kernel bridge (`kubridge`).

PPSSPP does not emulate IR. The app runs there, but nothing is sent.

## Install

1. Download `BeamPSP-<version>.zip` from the
   [releases](https://github.com/NarcisUntaru/BeamPSP/releases).
2. Extract it to the root of the memory stick. You get:

   ```
   PSP/GAME/BeamPSP/EBOOT.PBP
   PSP/GAME/BeamPSP/remotes/*.txt
   ```

3. Start **BeamPSP** from *Game → Memory Stick*.

## Controls

| Screen      | Button        | Action |
|-------------|---------------|--------|
| Remote list | ◀ ▶ / L R     | Browse remotes |
|             | ✕             | Open the remote |
|             | △             | Learn mode |
|             | □             | Settings |
|             | START         | Exit |
| Remote      | D-pad         | Move between buttons |
|             | ✕ (hold)      | Send (repeat while held) |
|             | L / R         | Previous / next page |
|             | SELECT        | Change the IR pulse width |
|             | ○             | Back to the list |
| Settings    | ▲ ▼           | Select a setting |
|             | ◀ ▶           | Change it |
|             | ○             | Save and go back |

Point the top edge of the PSP at the device. The range is a few metres:
the IR LED is made for IrDA, not for TV remotes.

## Adding remotes

Each `.txt` file in `PSP/GAME/BeamPSP/remotes/` is one remote:

```ini
name     = Samsung TV
protocol = samsung32
address  = 0x07

[buttons]
Power  = 0x02
Vol +  = 0x07
Vol -  = 0x0B
```

- The full syntax, the protocols and raw / Pronto codes are described in
  [docs/remote-format.md](docs/remote-format.md).
- If you have LIRC or IRDB codes for your device, convert them with
  `tools/beamconv.py` ([docs/import.md](docs/import.md)).

## Building

You need the [pspdev](https://github.com/pspdev/pspdev) toolchain in
`~/pspdev` (or set `PSPDEV`).

```sh
./build.sh           # -> build/EBOOT.PBP
tests/run.sh         # host unit tests (parser, encoders, layout, settings, tools)
tools/preview.sh     # UI screenshots in PPSSPP -> build/preview/
tools/release.sh     # release zip -> build/release/
```

The tests build the portable code with the host compiler and need a C11
compiler and Python 3.

## How it works

The IrDA port is a UART in SIR mode: every 0 bit becomes a short light
pulse. BeamPSP sets the UART to twice the carrier frequency (76 000 baud for
38 kHz) and sends `0x55` bytes during a mark. Each byte then produces a
steady train of pulses at the carrier frequency. Spaces are `0xFF` bytes:
only their start bit lights up, far below the frequency a TV listens to. The encoders turn a protocol, address and command into
mark/space timings, and the modulator turns those timings into UART bytes.

## License

[MIT](LICENSE). Brand names are used only to describe which devices a remote
file controls. BeamPSP is not affiliated with Sony or any TV manufacturer.
