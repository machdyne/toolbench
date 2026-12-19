# Toolbench

**Tools for RP2040 boards, one firmware each.** Toolbelt is what you're
using; Toolbench is your options. Each tool is a `.uf2` that runs on its own
or, better, from [Toolbelt](https://github.com/machdyne/toolbelt)'s drive,
and each has the same console on the USB serial port: Toolbelt's menu, its
looks and its keys.

**Status: version 1.0 (2026-12), the bridge's UART part. Not yet tested on
hardware:** 134 host checks, and the built firmware run end to end in an
RP2040 emulator (the PIO UARTs at their real bit timing, the hardware UART,
flow control, DTR, the computer's line settings, settings kept across a
restart, and started from Toolbelt and back).

## The tools

| Tool | What it does | Status |
|---|---|---|
| **bridge** | USB to UART: up to 4 ports, any pins | **1.0** |
| bridge | USB to I2C, SPI, 1-Wire, GPIO | planned |
| capture | logic analyzer (SUMP, for PulseView/sigrok) | planned |
| probe | SWD debug probe (CMSIS-DAP) | planned |
| prog | flashrom's serprog; I2C and SPI EEPROMs | planned |
| scope | the ADC as a slow oscilloscope | planned |
| gen | signal generator, frequency counter | planned |
| usbhost | the Werkzeug's USB host port | planned |

## Boards

| Board | Files |
|---|---|
| [Machdyne Werkzeug](https://github.com/machdyne/werkzeug) | `TOOL-werkzeug.uf2` |
| [Raspberry Pi Pico](https://www.raspberrypi.com/products/raspberry-pi-pico/) and Pico-compatible boards | `TOOL-pico.uf2` |

## Using a tool

Download it from the [releases](https://github.com/machdyne/toolbench/releases).

- **With Toolbelt:** copy `bridge-werkzeug.uf2` into the Toolbelt drive's
  `apps/` folder and choose it in Toolbelt's menu (or make it the default).
  In the tool, `T` (or the command `toolbelt`) goes back to Toolbelt's menu.
- **On its own:** hold BOOTSEL while plugging the board in and drop the file
  onto the RPI-RP2 drive. `B` (or `bootloader`) gets back to that drive.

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

## Building

Needs the [Pico SDK](https://github.com/raspberrypi/pico-sdk) 2.1.0 (with
TinyUSB) and an ARM toolchain. Toolbelt is a submodule (the menu comes from
it):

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
(BSD-3-Clause); Toolbelt's `lib/tbui` (the submodule, the same license).
