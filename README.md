# Toolbench

**Tools for RP2040 and RP2350 boards, one firmware each.** Toolbelt is what you're
using; Toolbench is your options. Each tool is a `.uf2` that runs on its own
or, better, from [Toolbelt](https://github.com/machdyne/toolbelt)'s drive,
and each has the same console on the USB serial port: Toolbelt's menu, its
looks and its keys.

> **Experimental.** These tools are new and have hardly been tested on
> real hardware yet (the RP2350 builds not at all): most of their testing so far is in an RP2040
> emulator. Expect bugs, and please report what you find (the board, the
> tool, what happened) as an issue.

**Status: version 1.0 (2026-12).** What has been tested, and how:

| Tool | On a board | In the emulator and on the computer |
|---|---|---|
| bridge | started and enumerated on a Werkzeug; data not yet checked on the pins | 134 host checks; the PIO UARTs at their real bit timing, the hardware UART, flow control, DTR, line settings, settings kept, started from Toolbelt |
| capture | not yet | 195 host checks; SUMP as sigrok speaks it against a signal on the pins, triggers, slow and 100 MHz rates, settings kept, started from Toolbelt |
| prog | not yet | 61 host checks; serprog as flashrom speaks it against an SPI flash modelled on the pins: ID, read, erase, program, the SPI clock, started from Toolbelt |
| probe | not yet | 106 host checks; CMSIS-DAP packets against an SWD target modelled bit by bit on the pins: DPIDR, power-up, the AP, the CPUID, RAM in blocks, WAIT, nRESET, started from Toolbelt |
| gen | not yet | 106 host checks; the outputs measured on the pins, the counter reading one back through a wire, started from Toolbelt |
| scope | not yet | 41 host checks; a square and a sine on ADC0: measurements, the trigger, the samples as text, the big view, started from Toolbelt |
| usbhost | not yet | 131 host checks: a keyboard's reports as typing in three layouts, descriptors in words, the console; not in the emulator (it has no second core) |

PulseView, sigrok, flashrom, OpenOCD and probe-rs themselves have not been
run against these tools yet, and usbhost has not yet met a real USB device.
The bench tests still to do are in [docs/testing.md](docs/testing.md).

## The tools

| Tool | What it does | Status |
|---|---|---|
| **bridge** | USB to UART: up to 4 ports, any pins | 1.0, experimental ([docs/bridge.md](docs/bridge.md)) |
| **capture** | logic analyzer for PulseView and sigrok: 8 or 16 channels, up to 100 MHz | 1.0, experimental ([docs/capture.md](docs/capture.md)) |
| **prog** | SPI flash programmer for flashrom (serprog), any pins | 1.0, experimental ([docs/prog.md](docs/prog.md)) |
| **probe** | debug probe (CMSIS-DAP, SWD) for OpenOCD, probe-rs, pyOCD | 1.0, experimental ([docs/probe.md](docs/probe.md)) |
| I2C, SPI, 1-Wire, GPIO | for scripts | in [machprog](https://github.com/machdyne/machprog)'s Werkzeug firmware, with `machctl` |
| **gen** | signal generator (two square waves, 8 Hz to 62.5 MHz) and frequency counter | 1.0, experimental ([docs/gen.md](docs/gen.md)) |
| **scope** | the ADC as a slow oscilloscope on the console: up to 500 kS/s, 0 to 3.3 V | 1.0, experimental ([docs/scope.md](docs/scope.md)) |
| **usbhost** | the Werkzeug's USB-A port as a USB host: what is plugged in; a USB keyboard as serial | 1.0, experimental, Werkzeug only ([docs/usbhost.md](docs/usbhost.md)) |

## Boards

| Board | Files |
|---|---|
| [Machdyne Werkzeug](https://github.com/machdyne/werkzeug) | `TOOL-werkzeug.uf2` |
| [Raspberry Pi Pico](https://www.raspberrypi.com/products/raspberry-pi-pico/) and Pico-compatible boards | `TOOL-pico.uf2` (every tool but usbhost) |
| [Raspberry Pi Pico 2](https://www.raspberrypi.com/products/raspberry-pi-pico-2/) (RP2350) | `TOOL-pico2.uf2` (every tool but usbhost) |
| Raspberry Pi Pico 2 W (RP2350) | `TOOL-pico2_w.uf2` (every tool but usbhost) |

The Pico 2 and Pico 2 W have the Pico's pinout, so every tool uses the same
pins as on the Pico (the tables below). On the RP2350, gen runs from 9 Hz to
75 MHz (its clock is 150 MHz) and capture has 448 KB of sample memory. The
RP2350 builds are for its Arm cores. **They have not yet run on a Pico 2**:
there is no RP2350 emulator for the tests, so they are built and
host-tested only. They run on their own (dropped onto the Pico 2's RP2350
drive) or from Toolbelt 1.5 and later, which runs on the Pico 2 too.

## Using a tool

Download it from the [releases](https://github.com/machdyne/toolbench/releases).

- **With Toolbelt:** copy `bridge-werkzeug.uf2` into the Toolbelt drive's
  `apps/` folder and choose it in Toolbelt's menu (or make it the default).
  In the tool, `T` (or the command `toolbelt`) goes back to Toolbelt's menu.
- **On its own:** hold BOOTSEL while plugging the board in and drop the file
  onto the RPI-RP2 drive (RP2350 on a Pico 2). `B` (or `bootloader`) gets back to that drive.

Then open the first serial port (the console, ACM0) with any terminal
program, for example `picocom /dev/ttyACM0` or `minicom -D /dev/ttyACM0`.

## The bridge (UART)

![The bridge's console: the four ports in a table, port 1's settings
below](docs/bridge.png)

Five serial ports appear: the console, and one for each UART (ports 1 to 4,
which are on only when switched on). On the Werkzeug, port 1 is on from the
start, on the Pmod connector's top row as a
[Pmod Type 3](https://digilent.com/reference/pmod/specification) UART
port, so a Pmod with a UART plugs straight in:

| Pmod pin | 1 | 2 | 3 | 4 | 5 | 6 |
|---|---|---|---|---|---|---|
| Werkzeug | GPIO19 | GPIO17 | GPIO15 | GPIO13 | GND | 3V3 |
| Port 1 | CTS (in) | TX (out) | RX (in) | RTS (out) | | |

Choose the pins, speed, format and flow control in the console's menu, then
`S` keeps them. Everything is in [docs/bridge.md](docs/bridge.md).

## capture (logic analyzer)

![capture's console: its settings, and where each channel is on the
board](docs/capture.png)

Two serial ports: the console, and the logic analyzer for PulseView
(*Openbench Logic Sniffer & SUMP compatibles*, the second port) or
`sigrok-cli -d ols:conn=/dev/ttyACM1`. On the Werkzeug, channels 0-7 are
the PMOD's pins (GPIO12-19); 16 channels, the first pin, the pulls and a
test signal are set on the console. [docs/capture.md](docs/capture.md).

## prog (SPI flash programmer)

Two serial ports: the console, and flashrom's:
`flashrom -p serprog:dev=/dev/ttyACM1 -r backup.bin`. On the Werkzeug, the
PMOD's top row is a Pmod SPI port (1 CS, 2 MOSI, 3 MISO, 4 SCK, 5 GND,
6 3V3); any four pins can be set on the console, where `:id` reads the
chip's JEDEC ID as a first check. [docs/prog.md](docs/prog.md).

## probe (debug probe)

A CMSIS-DAP v2 probe for ARM targets over SWD: `probe-rs list`,
`openocd -f interface/cmsis-dap.cfg ...`. On the Werkzeug, SWCLK is IO 1,
SWDIO IO 4 and nRESET IO 3 (where machprog's JTAG TCK and TMS are); any
pins can be set on the console, where `:idcode` reads the target's DPIDR as
a first check. On Linux the tools need a udev rule to open it; on Windows
it needs no driver. [docs/probe.md](docs/probe.md).

## gen (signal generator, frequency counter)

One serial port: the console. Output A runs from the start (1 kHz, 50 %,
PMOD 1 on the Werkzeug); `out a 2.5k 25` sets it, `out b 100` starts
output B (PMOD 2). The counter is on PMOD 3: a wire from PMOD 1 checks it.
Any pins can be set on the console. [docs/gen.md](docs/gen.md).

## scope (oscilloscope)

Two serial ports: the console, where the waveform is drawn (`W` for the
big view) with its measurements, and each capture as text (mV a line) for
scripts. ADC0 is IO 15 on the Werkzeug; 0 to 3.3 V only.
[docs/scope.md](docs/scope.md).

## usbhost (USB host, Werkzeug)

Switch the USB-A port's power on (the switch by it) and plug something
in: the console lists it, `I` shows its descriptors. A USB keyboard's
typing comes out of the second serial port (and a UART pin, `uart 0`), as
a terminal's keyboard sends it. [docs/usbhost.md](docs/usbhost.md).

## Building

Needs the [Pico SDK](https://github.com/raspberrypi/pico-sdk) 2.1.0 (with
TinyUSB) and an ARM toolchain. Toolbelt is a submodule (the menu comes from
it), and so is Pico-PIO-USB (usbhost's USB-A port):

    git clone --recursive https://github.com/machdyne/toolbench
    cd toolbench
    cmake -B build/werkzeug -DTBN_BOARD=werkzeug
    cmake --build build/werkzeug -j4

The files are in `build/werkzeug/apps/TOOL/`. The tests:
[docs/testing.md](docs/testing.md). A new tool:
[docs/apps.md](docs/apps.md).

## LLM-generated code

This project makes use of LLMs for code and documentation.

## License

[LICENSE.md](LICENSE.md). Third-party code: the Pico SDK and TinyUSB
(BSD-3-Clause); Toolbelt's `lib/tbui` (the submodule, the same license);
[Pico-PIO-USB](https://github.com/sekigon-gonnoc/Pico-PIO-USB) (the
submodule in `lib/pico-pio-usb`, MIT), in usbhost.
