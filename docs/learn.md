# Learn mode (experimental)

The PSP-1000 has no TV-remote receiver, only an IrDA transceiver. Learn mode
uses it anyway: every light pulse of a remote looks like a start bit to the
IrDA UART, so bytes arrive back to back while the remote sends a mark and
stop during a space. BeamPSP records when each byte arrives and rebuilds the
mark/space durations from that (`src/ir/capture.c`).

## On the PSP

1. In the remote list press **TRIANGLE** to open *Learn (experimental)*.
2. Press **CROSS**, point the remote at the PSP's IR port (top edge) and
   press one of its buttons within 3 seconds.
3. The screen shows the rebuilt signal and, if it is a known protocol
   (`samsung32`, `nec`, `necx`, `sony12/15/20`, `rc5`, `rc6`), the decoded
   address and command.
4. Press **TRIANGLE** to save it: the on-screen keyboard asks for a name
   (default `Learned 01`, `Learned 02`, ...; cancel = don't save). Buttons
   are appended to `remotes/learned.txt` and show up in the remote list
   right away. Names may not contain `=`, `#` or brackets (they are
   replaced); a name already used gets a ` 2`, ` 3`, ... suffix.

Unknown signals are saved as `raw`. In the `direct` modes the carrier is
estimated from the byte timing: inside a mark a new byte starts on the
first carrier pulse after the previous byte ended, so bytes arrive an exact
number of carrier periods apart (4 × 26.3 µs at 38 kHz and 115200 baud).
The byte values (which data bits saw a pulse) pick that number when several
fit. If there is no estimate, 38 kHz is used.

Test options: **SQUARE** switches the capture method (`driver`, `direct`,
`direct, irq off`) and **SELECT** the UART baud rate. Every capture is also
written to `capture_NN.bin` next to `EBOOT.PBP`.

## On the Mac

`./deploy.sh` moves the captures to `build/captures/<time>/` and copies
`remotes/learned.txt` to `build/learned.txt`. To inspect a capture:

```sh
python3 tools/capanalyze.py build/captures/*/capture_01.bin --histogram
```

It prints the timer calibration, UART error counts, the carrier estimate, every rebuilt signal
with its duration clusters, a Pronto code and a ready-to-paste `raw` button
line.

### Capture file format

Little-endian 32-bit words: `"BCAP"`, version `1`, mode, baud, duration_us,
count, dropped, polls, timer_us, systime_us, then `count` pairs of
(arrival time in µs, UART DR value: byte in bits 0–7, error flags FE/PE/BE/OE
in bits 8–11).
