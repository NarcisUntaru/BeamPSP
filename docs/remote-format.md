# BeamPSP remote file format

One remote (device) per file. Files live on the memory stick in
`ms0:/PSP/GAME/BeamPSP/remotes/` and must end in `.txt`.
Remotes are listed in alphabetical order of file name.

## Example

```ini
# Samsung TV
name     = Samsung TV
protocol = samsung32
address  = 0x07

[buttons]
Power  = 0x02
Vol +  = 0x07
Vol -  = 0x0B
Input  = nec 0x04 0x08          # different protocol for one button
Light  = raw 38000 9000 4500 560 560 560 1690 560
```

## Syntax

- Plain ASCII text, one statement per line. Line endings `\n` or `\r\n`.
- `#` starts a comment, either on its own line or after a value.
- Blank lines are ignored.
- Statements are `key = value`. Spaces around `=` and at the ends of the
  key and value are ignored; spaces *inside* a key are kept (`Vol +`).
- Keys in the header are case-insensitive. Button names are shown exactly
  as written.
- Numbers are decimal (`7`) or hexadecimal (`0x07`).

## Header

Everything before `[buttons]`.

| Key        | Required | Meaning |
|------------|----------|---------|
| `name`     | yes      | Name shown in the remote list (max 31 chars). |
| `protocol` | yes      | Default protocol for the buttons (see below). |
| `address`  | depends  | Default device address. Required by every protocol except `raw`. |
| `carrier`  | no       | Carrier frequency in Hz. Defaults to the protocol's own value. |
| `repeat`   | no       | Frames sent per button press, 1–10. Defaults to the protocol's own value. |

## Buttons

Everything after `[buttons]`, one button per line, in the order they are
shown on screen. Max 64 buttons per remote, names up to 31 chars.

While a button is held, the protocol's repeat frame is sent every frame
period: the full frame for `samsung32`, `sony*`, `rc5`, `rc6` and `raw`,
the short repeat code for `nec` / `necx`. For `rc5` / `rc6` the toggle bit
flips on every new press and stays the same while the button is held.
A `raw` (or Pronto) signal that ends with a space uses that space as the
gap before the next frame; one that ends with a mark gets 40 ms of silence.

Lines can be up to 4095 characters long (enough for big Pronto codes).

A button value has one of these forms:

| Form | Meaning |
|------|---------|
| `Name = <command>` | Default protocol and address from the header. |
| `Name = <protocol> <address> <command>` | Own protocol and address. |
| `Name = raw <carrier> <mark> <space> <mark> ...` | Raw mark/space durations in µs, starting with a mark. Max 256 durations. |
| `Name = pronto <word> <word> ...` | Pronto HEX code (4 hex digits per word), see below. |

### Pronto HEX

Supported Pronto types:

- `0000` (learned code): `0000 <freq> <once pairs> <repeat pairs> <bursts...>`.
  The *once* sequence is sent when the button is pressed, the *repeat*
  sequence while it is held (if there is none, *once* is repeated). Max
  128 pairs per sequence. The carrier is `4145146 / freq` Hz.
- `5000` (RC5): `5000 <freq> 0000 0001 <system> <command>`, sent as `rc5`.
- `5001` (RC6): `5001 <freq> 0000 0001 <system> <command>`, sent as `rc6`.

Codes from LIRC config files and IRDB CSV files can be converted with
`tools/beamconv.py`, see [import.md](import.md).

## Protocols

| Name        | Address bits | Command bits | Carrier | Default repeat | Status |
|-------------|--------------|--------------|---------|----------------|--------|
| `samsung32` | 8            | 8            | 38 kHz  | 3              | ✅ tested |
| `nec`       | 8            | 8            | 38 kHz  | 1 (+ repeat code) | ✅ implemented, untested |
| `necx`      | 16           | 8            | 38 kHz  | 1 (+ repeat code) | ✅ implemented, untested |
| `sony12`    | 5            | 7            | 40 kHz  | 3              | ✅ implemented, untested |
| `sony15`    | 8            | 7            | 40 kHz  | 3              | ✅ implemented, untested |
| `sony20`    | 13 (5 device + 8 extended) | 7 | 40 kHz  | 3              | ✅ implemented, untested |
| `rc5`       | 5            | 6 (7 ext.)   | 36 kHz  | 1              | ✅ implemented, untested |
| `rc6`       | 8            | 8            | 36 kHz  | 1              | ✅ implemented, untested |
| `raw`       | —            | —            | given   | 1              | ✅ implemented, untested |


## Errors

A file with errors is still listed: bad lines are skipped, and the remote
shows a warning with the first error's line number. Details go to
`ms0:/PSP/GAME/BeamPSP/log.txt`.
