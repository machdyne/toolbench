# prog: an SPI flash programmer for flashrom

[flashrom](https://flashrom.org) reads, writes and erases SPI flash
chips (BIOS chips, FPGA configuration flash, the flash on routers and
boards) through many programmers; one of them is **serprog**, a protocol
over a serial port. prog speaks serprog on its second serial port, with
SPI on any four pins.

**Status: 1.0, experimental: tested in an emulator only** (below), not
yet on a board or with flashrom itself; the bench test is in
[testing.md](testing.md).

## Using it

1. Copy `prog-werkzeug.uf2` (or `-pico`) into the Toolbelt drive's
   `apps/` and start it (or drop it onto RPI-RP2, or RP2350 on a Pico 2, on its own).
2. Two serial ports appear: the console (ACM0) and flashrom's (ACM1). On
   Linux, `/dev/serial/by-id/usb-Machdyne_Toolbench_prog_…-if02` is always
   flashrom's.
3. Connect the chip (below), then:

        flashrom -p serprog:dev=/dev/ttyACM1                     # which chip?
        flashrom -p serprog:dev=/dev/ttyACM1 -r backup.bin       # read it
        flashrom -p serprog:dev=/dev/ttyACM1,spispeed=8M -w new.bin

`spispeed` sets the SPI clock (up to about 31 MHz; the next speed down
from what is asked: `spispeed=8M` gives 7.8 MHz). Without it, the speed set
on the console (8 MHz unless changed). Long wires want a slower clock:
`spispeed=1M` if reads differ.

The console's `:id` (or `id` from a script) reads the chip's JEDEC ID
without flashrom: a quick check of the wiring. "no chip answers" means
MISO stayed high.

**ModemManager** may probe the port for a few seconds after it appears;
see [capture.md](capture.md) for the udev rule that stops it.

## Wiring

**3.3 V chips only.** The board's pins are 3.3 V; a 1.8 V chip needs a
level shifter. The chip needs power: the Pmod's 3.3 V pin, or its own
board's. Reading a chip that sits on a powered board (in-circuit) may work
or not, depending on what else drives its pins.

**Werkzeug** (the default): the PMOD's top row as a Pmod SPI port
(Digilent's Type 2A, from the host's side), the same pins as machprog's
MMOD socket and ldprog:

| PMOD pin | 1 | 2 | 3 | 4 | 5 | 6 |
|---|---|---|---|---|---|---|
| GPIO | 19 | 17 | 15 | 13 | | |
| SPI | CS | MOSI (to the chip's DI) | MISO (from its DO) | SCK | GND | 3V3 |

A SOIC-8 SPI flash (25-series): 1 CS, 2 DO (MISO), 3 /WP (to 3.3 V),
4 GND, 5 DI (MOSI), 6 CLK, 7 /HOLD (to 3.3 V), 8 VCC.

**Raspberry Pi Pico**: SPI0's usual pins: GPIO16 MISO (pin 21), 17 CS
(22), 18 SCK (24), 19 MOSI (25).

Any other four pins work: set them on the console.

## Settings (on the console, ACM0)

| Setting | Command | |
|---|---|---|
| CS, SCK, MOSI, MISO pin | `cs gpio19`, `sck gpio13` ... | four different GPIOs, not the board's own |
| Speed | `speed 8000` (kHz) | until flashrom sets one: 100 to 24000 |

The same keys as every Toolbench tool (`S` keeps the settings, `?` the
keys). The status box shows flashrom's operations and bytes as it works,
and the JEDEC ID it last read.

**The pins are let go** (inputs; CS pulled up so the chip stays
deselected) whenever flashrom is not using them: from the start, when
flashrom says so at its end, and when its port closes. The board can stay
connected to a target that runs.

## How it works

SPI mode 0, MSB first, in PIO (four PIO cycles a bit), with chip select
from the CPU. serprog's SPI operation (write n bytes, then read m) streams
both ways: neither length has a limit, so flashrom reads a whole chip in
one operation, as fast as USB takes it (about 1 MB/s at full speed).

The serprog commands it answers: NOP, the interface version (1), the
command map, the name ("Toolbench prog"), the serial buffer, the bus type
(SPI), the largest write and read (no limit), sync, set the bus type,
the SPI operation, the SPI clock, the pin state, chip select 0. Not the
parallel and LPC bus commands.

## USB

2E8A:1025, product "Toolbench prog", as the other tools (device release
`0x2Mmm`); two CDC ACM interfaces: "Toolbench prog console" (interface 0)
and "Toolbench prog serprog" (interface 2).

## How it was tested

- **Host tests** (`make -C test`, 61 checks): serprog against an SPI flash
  modelled in C: every query, the command map bit for bit, many queries at
  once (every answer whole), the bus type, the clock, the pins, the JEDEC
  ID, reads of 1000 bytes and 64 KB coming back in small pieces, erase and
  page program with the bytes arriving five at a time, commands queued
  behind an operation's reading, a port closed partway (chip select let
  go); the console.
- **Emulator** (`test/emu/prog-emu.ts`): the firmware in rp2040js with an
  SPI flash modelled on the PMOD's pins, driven bit by bit by the PIO: the
  start flashrom makes, the JEDEC ID, a 4 KB read, erase, program, read
  back, mode 0, SCK's period as set (2 MHz asked: 1.95 MHz), the pins let
  go, the console's `id`; and started from Toolbelt.
- Not yet: flashrom itself, and a real chip on a real board.

## Later

I2C EEPROMs (24Cxx) are not SPI and flashrom does not do them; they
belong with machprog's `machctl` (I2C from scripts) or a mode of their
own here.
