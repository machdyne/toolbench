# gen: a signal generator and frequency counter

Two square-wave outputs on any pins, from 8 Hz to 62.5 MHz at any duty
cycle (9 Hz to 75 MHz on the RP2350, whose clock is 150 MHz), and a frequency counter that measures frequency, period and duty
cycle. A clock for a chip on a breadboard, a PWM signal for a servo or an
LED, a test signal for capture or scope; the counter checks an oscillator
or a timer.

**Status: 1.0, experimental: tested in an emulator only** (below), not
yet on a board with an oscilloscope or a counter to compare against; the
bench test is in [testing.md](testing.md).

## Using it

1. Copy `gen-werkzeug.uf2` (or `-pico`) into the Toolbelt drive's `apps/`
   and start it (or drop it onto RPI-RP2, or RP2350 on a Pico 2, on its own).
2. One serial port appears: the console. Open it (`picocom
   /dev/ttyACM0`).
3. Output A is on from the start, at 1 kHz and 50 %. A wire from output A
   to the counter's pin and the counter reads it back: the first check.

The quickest way to change an output is one command:

    out a 2.5k 25      output A at 2.5 kHz, 25 % high
    out a 1m           1 MHz (the duty as it was)
    out b 100          output B at 100 Hz, on
    out b off          output B off (its pin let go)

The settings box does the same one setting at a time (`ahz 10k`, `aduty
75`, `bon on`, `bpin gpio13`).

## Wiring

**3.3 V signals.** The outputs drive 3.3 V; the counter's input takes
0 to 3.3 V (not 5 V). Connect the grounds.

**Werkzeug** (the default): the PMOD's top row.

| PMOD pin | 1 | 2 | 3 | 5 |
|---|---|---|---|---|
| GPIO | 19 | 17 | 15 | GND |
| gen | output A | output B (off) | counter | |

A wire from PMOD 1 to PMOD 3 measures output A.

**Raspberry Pi Pico**: output A on GPIO0 (pin 1), output B on GPIO2
(pin 4, off), the counter on GPIO5 (pin 7).

## Settings (on the console, ACM0)

| Setting | Command | |
|---|---|---|
| Output A, B | `aon on`, `bon off` | running, or the pin let go |
| A pin, B pin | `apin gpio19`, `bpin gpio17` | any GPIO, not the board's own |
| A, B frequency | `ahz 1k`, `bhz 2.5m` | 8 Hz to 62.5 MHz (k, m); RP2350: 9 Hz to 75 MHz |
| A, B duty | `aduty 50`, `bduty 10` | percent high, 0 to 100 |
| Counter pin | `counter gpio15`, `counter none` | an **odd** GPIO (below) |
| Gate | `gate 100ms`, `gate 1s`, `gate 10s` | how long it counts: longer, finer |

The same keys as every Toolbench tool (`S` keeps the settings, `?` the
keys). The status box shows each output as it really runs (the frequency
and duty the hardware gives, which can differ a little from what was asked
at high frequencies) and the counter's reading.

**Limits, from the RP2040's PWM:**

- Each pair of GPIOs (0-1, 2-3, ... 14-15, then 16-17 again) is one PWM
  slice with one frequency: both outputs on one slice need the same
  frequency (the console says so).
- The counter needs an odd GPIO (a slice's B input) and a slice that no
  running output uses.
- The frequency is clk_sys (125 MHz; 150 MHz on the RP2350) divided by a whole number of counts
  and a divider in sixteenths: exact for most round frequencies, close
  for the rest. At high frequencies, fewer counts: 62.5 MHz is 2 counts a
  period, so its duty can only be 0, 50 or 100 %.

## The counter

It counts rising edges for the gate's time (0.1, 1 or 10 s), then the
time the input is high for 0.1 s, in turn. The frequency's resolution is
one edge per gate (1 Hz with a 1 s gate); the period is worked out from
the frequency. Up to about 60 MHz (clk_sys / 2); below the gate's
frequency (an edge per gate) it says "no edges". The input has a weak
pull-down, so an open pin reads nothing rather than noise.

## How it works

Each output is a PWM slice (a divider, a counter that wraps, a compare
level): gen works out the divider and wrap that come closest to the
frequency with the most counts a period (the finest duty). The counter
is another slice, clocked by its B pin (rising edges, or clk_sys while
the pin is high), with an interrupt that counts the 16-bit counter's
wraps.

## USB

2E8A:1025, product "Toolbench gen", as the other tools (device release
`0x2Mmm`); one serial port (CDC ACM): the console.

## How it was tested

- **Host tests** (`make -C test`, 106 checks): the frequency and duty
  arithmetic across the whole range (exact where it can be, the closest
  otherwise), the checks (slices shared, the counter's pin), the `out`
  command, the console on a VT100.
- **Emulator** (`test/emu/gen-emu.ts`): the firmware in rp2040js with a
  wire from output A to the counter: output A's frequency and duty
  measured on the pin, the counter's reading of it, `out a 10k 25` and
  the counter following, output B, `out b off` letting the pin go; and
  started from Toolbelt.
- Not yet: on a board, against an oscilloscope or another counter.
