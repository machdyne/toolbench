# capture: a logic analyzer

8 or 16 channels, up to 100 MHz, 192 KB of sample memory (448 KB on the
RP2350), with triggers.
It speaks the Openbench Logic Sniffer's protocol (SUMP), so **PulseView**
and **sigrok-cli** use it with their driver "Openbench Logic Sniffer &
SUMP compatibles" (`ols`), with all of sigrok's protocol decoders.

**Status: 1.0, experimental: tested in an emulator only** (below), not
yet on a board or with PulseView itself; the bench test is in
[testing.md](testing.md).

## Using it

1. Copy `capture-werkzeug.uf2` (or `-pico`) into the Toolbelt drive's
   `apps/` and start it (or drop it onto RPI-RP2, or RP2350 on a Pico 2, on its own).
2. Two serial ports appear: the console (ACM0) and the logic analyzer
   (ACM1). On Linux, `/dev/serial/by-id/usb-Machdyne_Toolbench_capture_…-if02`
   is always the logic analyzer.
3. **PulseView:** *Connect to a device*: driver *Openbench Logic Sniffer &
   SUMP compatibles*, *Serial port*, the second port (ACM1), *Scan for
   devices*, choose "Toolbench capture", *OK*. Choose the sample rate and
   the number of samples, and *Run*.
4. **sigrok-cli:**

        sigrok-cli -d ols:conn=/dev/ttyACM1 --config samplerate=1m --samples 10000 -o out.sr
        sigrok-cli -d ols:conn=/dev/ttyACM1 --config samplerate=4m --samples 8192 -t 3=1 -P uart:rx=3

Inputs are 3.3 V. Connect the grounds.

**ModemManager** (Ubuntu, Fedora) sends modem commands to every new serial
port for a few seconds after it appears. If PulseView finds nothing at
first, wait a moment, or tell ModemManager to leave the board alone:

    # /etc/udev/rules.d/99-toolbench.rules
    ATTRS{idVendor}=="2e8a", ATTRS{idProduct}=="1025", ENV{ID_MM_DEVICE_IGNORE}="1"

## The channels

Channels are consecutive GPIOs, from the *first pin* (the PIO reads them in
one go). The console shows where each is on the board.

**Werkzeug** (the default: 8 channels on the PMOD, GPIO12-19):

| Channel | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 |
|---|---|---|---|---|---|---|---|---|
| GPIO | 12 | 13 | 14 | 15 | 16 | 17 | 18 | 19 |
| PMOD pin | 10 | 4 | 9 | 3 | 8 | 2 | 7 | 1 |

(The PMOD's top row is pins 1-4 and its bottom row 7-10; 5, 6, 11 and 12
are ground and 3.3 V.) 16 channels from GPIO0 take the IO header's
GPIO0-11 and the PMOD's GPIO12-15. GPIO20-25 are the board's own (the LEDs,
the USB host port).

**Raspberry Pi Pico** (the default: 16 channels, GPIO0-15, the Pico's pins
1-20 less its grounds).

## Settings (on the console, ACM0)

The same screen and keys as Toolbelt and the bridge: Up and Down choose a
setting, Left and Right change it, `S` keeps the settings (they come back
at the next start), `R` reverts, `D` the board's defaults, `T` back to
Toolbelt, `?` the keys. A value that cannot work with the others (16
channels from GPIO12 would reach the Werkzeug's LEDs) is not taken, and the
message says why.

| Setting | Command | Values |
|---|---|---|
| Channels | `channels 8`, `channels 16` | 16 channels halve the samples (98,304) |
| First pin | `first gpio12` | channel 0's GPIO; the others follow it |
| Inputs | `pull none`, `pull down`, `pull up` | the channels' pulls (default: down, so an open input reads 0) |
| Test signal | `test gpio14`, `test none` | a square wave on any pin (below) |
| Test speed | `testspeed 1k`, `10k`, `100k`, `1m` | its frequency |

The status box shows what the analyzer is doing: ready, waiting for the
trigger (and which stage), capturing, sending; and after a capture, how
many samples at what rate and where the trigger was.

**The test signal** checks the analyzer without anything connected: put it
on one of the channels' own pins (`test gpio14` on the Werkzeug is
channel 2) and capture: the RP2040 reads its own output, no wire needed.
On another pin, wire it to a channel.

## Triggers

PulseView's trigger options for this driver are a level per channel: 0 or
1. Up to four stages, one after another: with channel 3 at 0 in stage 1
and at 1 in stage 2, the trigger is channel 3's rising edge. The capture
ratio (how much of the capture comes before the trigger) is kept: with 8192 samples and 25%
before the trigger, the trigger is at sample 2048.

The trigger waits until the samples before it are in, so the whole
capture is real samples. Then it runs until the samples after it are in,
and stops.

**How the trigger is found:** the sampling is hardware (PIO and DMA), but
the trigger is looked for by the RP2040's CPU, a few thousand samples at a
time between USB's turns, while DMA goes round the sample memory. At high
sample rates it can fall behind; it then skips ahead (a trigger in what it
skipped is missed) and keeps 4096 samples of memory free so the capture
stays whole. Without a trigger, every rate up to 100 MHz is pure hardware.
Up to which rate triggers are dependable on the board is for the bench
test to say.

## Rates

clk_sys runs at 100 MHz, SUMP's own reference, so every rate the protocol
asks for (100 MHz / (divider + 1)) is a whole number of cycles: 100, 50,
25, 20 MHz ... down to 10 Hz. Down to 1.5 kHz the PIO's clock divider sets
the rate; below that a loop in the PIO program counts the cycles.

| Channels | Samples | At 100 MHz | At 1 MHz |
|---|---|---|---|
| 8 | 196,608 | 1.97 ms | 0.2 s |
| 16 | 98,304 | 0.98 ms | 0.1 s |

The samples go to the computer after the capture, at about 1 MB/s.

## Not supported

- RLE (run-length encoding): leave PulseView's *RLE* off.
- Rates above 100 MHz (the OLS's "demux"), an external clock, the noise
  filter, serial triggers.
- More than 16 channels.

## USB

2E8A:1025, product "Toolbench capture", as Toolbelt and the bridge (device
release `0x2Mmm`); two CDC ACM interfaces: "Toolbench capture console"
(interface 0) and "Toolbench capture SUMP" (interface 2).

## How it was tested

- **Host tests** (`make -C test`): the protocol (every command, the counts
  as sigrok packs them, five resets resynchronising a cut command), the
  metadata byte for byte, the trigger (every position in a word, the ring
  wrapping, two stages, a zero, 16 channels), the samples back (newest
  first, the groups, inverted), the timing of every rate down to 10 Hz, and
  the console in each look.
- **Emulator** (`test/emu/capture-emu.ts`): the firmware in rp2040js, with
  an 8-bit counter on the PMOD's pins and a USB host speaking SUMP as
  sigrok's driver does: ID and metadata; a capture at 1 MHz (the counter
  read back in order); a two-stage trigger on a rising edge, at the sample
  the delay count says; a 1 kHz capture (the PIO loop); a trigger at 100
  MHz that comes only after DMA went round the whole memory; settings kept
  through a restart; and started from Toolbelt.
- Not yet: PulseView itself, and a real board.
