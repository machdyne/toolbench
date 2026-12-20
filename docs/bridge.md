# The bridge: USB to UART

**Status: 1.0, experimental.** Tested in an emulator; on a Werkzeug it has
started and enumerated, but data on the pins is not yet checked (the bench
test: [testing.md](testing.md)).

One USB device, five serial ports:

| Port | Linux | Windows | What it is |
|---|---|---|---|
| console | `/dev/ttyACM0` (`…-if00`) | the first COM port | the menu |
| port 1 | `/dev/ttyACM1` (`…-if02`) | | UART 1 |
| port 2 | `/dev/ttyACM2` (`…-if04`) | | UART 2 |
| port 3 | `/dev/ttyACM3` (`…-if06`) | | UART 3 |
| port 4 | `/dev/ttyACM4` (`…-if08`) | | UART 4 |

The `ttyACM` numbers depend on what else is plugged in. The names under
`/dev/serial/by-id/` don't: they end in the interface number above, for
example `usb-Machdyne_Toolbench_bridge_E6614C311B4A5D2F-if02` is always
port 1 of that board. Each interface also has its name ("Toolbench bridge
UART 1"), which some programs show.

USB ID `2E8A:1025` (as Toolbelt; the RP2040's vendor ID, Machdyne's
product ID), device release `0x2Mmm` for Toolbench version M.mm (Toolbelt's
is `0x1Mmm`), serial number the flash chip's unique ID.

## The ports

A port that is **off** still has its serial port on the computer, so the
port numbers never move; nothing it receives goes anywhere.

A port that is **on** has:

| Setting | Values | |
|---|---|---|
| TX pin | a GPIO, or none | the board's output |
| RX pin | a GPIO, or none | the board's input (pulled up) |
| RTS pin | a GPIO, or none | output, low = "send to me" |
| CTS pin | a GPIO, or none | input, low = "you may send" (pulled up) |
| DTR pin | a GPIO, or none | output, low = the computer's DTR on |
| Speed | 300 to 3,000,000 | baud |
| Data bits, parity, stop bits | 5–8, N/E/O, 1–2 | for example 8N1, 7E1 |
| Flow control | none, RTS/CTS | |
| Settings | from computer, fixed | |

**Settings: from computer** (the default): when a program opens the port
at 9600 7E1, the port runs at 9600 7E1, until the next program sets
another. **Fixed**: the port keeps the menu's speed and format, whatever
the program asks for; for programs that can't set them.

**Flow control: RTS/CTS** stops sending while CTS is high, and raises RTS
when the bridge's 4 KB receive buffer is nearly full. **None**: CTS is only
read (and shown), and the RTS pin follows the computer's RTS signal, so a
program can drive it (some boards' reset or boot lines are wired to it).

**DTR** always follows the computer's DTR (on: the pin low). Many programs
switch DTR on when they open a port and off when they close it.

**Break**: a program's break (for example `tcsendbreak`) holds TX low for
its duration.

## Pins and UARTs

Any GPIO the board doesn't use itself can be any signal. The RP2040 has
two hardware UARTs, each on fixed pins; a port whose TX and RX are such
pins uses one:

| | TX | RX | CTS | RTS |
|---|---|---|---|---|
| UART0 | 0, 12, 16, 28 | 1, 13, 17, 29 | 2, 14, 18 | 3, 15, 19 |
| UART1 | 4, 8, 20, 24 | 5, 9, 21, 25 | 6, 10, 22, 26 | 7, 11, 23, 27 |

Every other port gets a UART made in PIO (one state machine to send, one
to receive; the RP2040 has eight). The status line under a port's settings
says which ("Runs on UART0", "Runs on PIO0"), or why the port can't run
("GPIO17 is port 1's TX"). Both kinds do the same things at the same
speeds. A character with a framing or parity error is dropped and
counted (CDC ACM has no way to mark it to the computer), on both kinds;
so is one that arrives while the 4 KB buffer is full. RTS/CTS: on a hardware UART port whose RTS and CTS pins are also
that UART's (the table above), the UART itself does it and stops within a
character. Otherwise the bridge watches CTS, and the characters already
queued still go out after CTS goes high: up to 8 on a PIO port, up to 32 on
a hardware UART. Most devices raise CTS well before their buffer is full,
so this rarely matters.

## The Werkzeug

The board's own pins (GPIO20 to 25: LEDs, USB host, …) can't be used.
The menu names the others by where they are: `PMOD 2`, `IO 4`.

| Port | TX | RX | RTS | CTS | Start |
|---|---|---|---|---|---|
| 1 | GPIO17 (Pmod 2) | GPIO15 (Pmod 3) | GPIO13 (Pmod 4) | GPIO19 (Pmod 1) | on |
| 2 | GPIO0 | GPIO1 | | | off |
| 3 | GPIO4 | GPIO5 | | | off |
| 4 | GPIO16 (Pmod 8) | GPIO14 (Pmod 9) | GPIO12 (Pmod 10) | GPIO18 (Pmod 7) | off |

Ports 1 and 4 are [Pmod Type 3](https://digilent.com/reference/pmod/specification)
(UART) on the top and bottom rows, as a host: a Pmod with a UART (a GPS, a
Bluetooth or RS-485 module, …) plugs straight in. To talk to another
board's UART instead, cross the wires: its RX to Pmod 2, its TX to
Pmod 3, and the grounds together. All are 3.3 V.

All start at 115200 8N1, flow control none, settings from the computer.

## The Raspberry Pi Pico

Port 1 on GPIO0/1 (the Pico's pins 1 and 2) is on from the start; ports 2
to 4 on GPIO 4/5, 8/9 and 12/13 are off. GPIO23 to 25 and 29 are the
board's own. The menu names pins by GPIO and the Pico's pin numbers.

## The console

Any terminal, at any speed. The full-screen menu, its looks (`ui`) and
themes are Toolbelt's: see Toolbelt's README. On a terminal that answers
nothing, and with `ui plain`, the console is a line of text per command.

### Keys

| On the ports | |
|---|---|
| Up, Down, 1–4 | choose a port |
| Enter, Right, Tab | its settings |
| Space | on or off |

| On a port's settings | |
|---|---|
| Up, Down | choose a setting |
| Left, Right, +, − | change it |
| 0–9, then Enter | type a pin number or a speed |
| Space | switch (on/off, from computer/fixed) |
| Esc | back to the ports |

| Anywhere | |
|---|---|
| S | keep the settings (they come back at the next start) |
| R | back to the kept settings |
| D | the board's defaults (until S) |
| T | back to Toolbelt (when started from it) |
| B | the chip's own bootloader (the RPI-RP2 drive; RP2350 on a Pico 2) |
| L | draw the screen again |
| ? or H | the keys |
| : | type a command |

A change applies at once; only the changed port restarts.

### Commands

The same as the keys, for scripts. Type them after `:` on the full
screen, or just send them (with `ui plain`, or with a script: one per
line, ending in Enter):

    port 1 on tx 17 rx 15 rts 13 cts 19 dtr none baud 115200 format 8N1 flow rtscts follow on
    port 2 off
    port 3 on tx gp8 rx gp9 baud 9600 format 7E1 follow off
    show
    save

| Command | |
|---|---|
| `port N …` | N is 1–4, then any of: `on`, `off`, `tx`/`rx`/`rts`/`cts`/`dtr` and a GPIO number (`17`, `gp17`, `gpio17`) or `none` (`-`), `baud` (`speed`) and a number, `format` and for example `8N1`, `flow none` or `flow rtscts`, `follow on` (settings from the computer) or `follow off` (fixed) |
| `show` (`list`) | all the ports, and whether each runs |
| `save` | keep the settings |
| `load` (`revert`) | back to the kept settings |
| `defaults` | the board's defaults |
| `toolbelt` | back to Toolbelt |
| `bootloader` | the RPI-RP2 drive (RP2350 on a Pico 2) |
| `ui auto\|full\|basic\|plain` | the console's look (kept by `save`) |
| `theme midnight\|dusk\|feather\|wing\|fawn` | its colours (kept by `save`) |
| `help` | the commands |

A command that can't apply says why, and changes nothing.

## The settings in flash

The settings are kept in the last 4 KB of the first 256 KB of flash
(0x3F000), with a checksum: if it is wrong (a new board, another
firmware there before), the board's defaults apply. The firmware declares
that block (`picotool info` shows it as "Toolbench settings"), so
Toolbelt keeps it when it starts the bridge, and the settings survive
switching to another app and back.

## The LEDs (Werkzeug)

Green: on while the bridge runs. Red: flickers with data on any port.
