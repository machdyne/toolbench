# scope: the ADC as a slow oscilloscope

The RP2040's ADC as an oscilloscope on the console: a waveform drawn in
the terminal, with a trigger and its measurements (minimum, maximum,
mean, peak to peak, frequency). 0 to 3.3 V, 12 bits, up to 500,000
samples a second: audio, a PWM's filtered output, a slow serial line, a
supply's ripple, a sensor. Each capture also goes out as text on a second
serial port, for a script or a spreadsheet.

**Status: 1.0, experimental: tested in an emulator only** (below), not
yet on a board with a known signal; the bench test is in
[testing.md](testing.md).

## Using it

1. Copy `scope-werkzeug.uf2` (or `-pico`) into the Toolbelt drive's
   `apps/` and start it (or drop it onto RPI-RP2, or RP2350 on a Pico 2, on its own).
2. Two serial ports appear: the console (ACM0) and the samples (ACM1).
3. Connect the signal to ADC0 and its ground to GND. A first check: gen's
   output, or the board's 3V3 through a resistor divider.

The console draws the waveform below the settings (in Braille
characters on a full screen with UTF-8, in `#` otherwise). **W** shows it
big, the whole screen; any key goes back.

On the second port, each capture as text: a line saying what it is, then
one sample a line, in millivolts:

    # scope ADC0 100000 S/s 1440 samples mV rising
    512
    519
    ...

`cat /dev/ttyACM1 > capture.txt`, or read it from Python. A capture is sent
whole before the next one starts going out.

## Wiring

**0 to 3.3 V only.** The ADC's inputs take 0 to 3.3 V: more, or a
negative voltage, can damage the RP2040. Divide larger signals down
(two resistors), and offset AC signals to mid-scale (a capacitor and two
resistors to 3V3 and GND). Connect the grounds.

**Werkzeug** (the default): the IO header's ADC pins.

| IO header | 15 | 16 | 17 | 18 | 19 |
|---|---|---|---|---|---|
| GPIO | 26 | 27 | 28 | 29 | |
| scope | ADC0 | ADC1 | ADC2 | ADC3 | GND |

**Raspberry Pi Pico**: ADC0-2 on GPIO26-28 (pins 31, 32, 34), the ADC's
ground on pin 33. ADC3 is the Pico's own (VSYS / 3), not on a pin: the
console refuses it.

## Settings (on the console, ACM0)

| Setting | Command | |
|---|---|---|
| Input | `input adc0` .. `adc3` | |
| Rate | `rate 500k`, `100k`, `10k`, `1k` | samples a second (500k, 250k, 100k, 50k, 25k, 10k, 5k, 2.5k, 1k); the screen shows 1440 samples: 2.9 ms across at 500k, 1.4 s at 1k |
| Range | `range full`, `range fit` | 0 to 3.3 V, or fitted to the signal |
| Trigger | `trigger auto`, `rising`, `falling`, `none` | below |
| Level | `level 1650` | the trigger's level, mV |
| Run | `run run`, `run hold` | hold keeps the last capture on the screen |

The same keys as every Toolbench tool (`S` keeps the settings, `?` the
keys); `W` the big view.

**The trigger.** Rising (or falling) waits for the signal to cross the
level, and shows only triggered captures: the waveform stands still, a
quarter of the screen before the crossing. Auto triggers on a rising edge
when there is one and shows the signal anyway when there is not (a DC
level, a signal below the level). None shows each capture as it comes. The
trigger has hysteresis (about 65 mV), so noise around the level does not
trigger it.

**The measurements** are of the shown capture: the frequency counts the
signal's crossings of its own middle, so it needs at least two periods on
the screen (a slower rate for slow signals).

## How it works

The ADC runs free at the rate, each sample to memory by DMA: 2880 samples
a capture, twice what is shown, so the trigger can be looked for with
room before and after it. Then the trigger, the window around it, the
measurements, and the plot: each of the plot's columns covers 20 samples
(at 72 columns), drawn from their minimum to their maximum and joined to
the next, so a fast edge shows as a line, not a gap. The screen is
redrawn up to five times a second.

The ADC is not a real oscilloscope's: about 9 effective bits, an input
that loads the signal a little (a few kΩ at the fastest rates), and no
protection; for anything above a few tens of kHz, and anything not 0 to
3.3 V, use a real one.

## USB

2E8A:1025, product "Toolbench scope", as the other tools (device release
`0x2Mmm`); two serial ports (CDC ACM): the console ("Toolbench scope
console") and the samples ("Toolbench scope samples").

## How it was tested

- **Host tests** (`make -C test`, 41 checks): the trigger (rising,
  falling, hysteresis against noise, none found), the measurements (a
  square, a sine, a flat line), the plot (Braille and ASCII, its rows and
  edges), the console on a VT100: the settings, the status, the plot, the
  big view, plain and basic terminals.
- **Emulator** (`test/emu/scope-emu.ts`): the firmware in rp2040js with a
  signal on ADC0: a 1 kHz square's measurements on the console, the
  samples port's header and 1440 samples, the trigger at sample 360, the
  period in samples; a 2.5 kHz sine with a falling trigger at 2 V; a
  slower rate; the big view; and started from Toolbelt.
- Not yet: on a board, against a known signal.
