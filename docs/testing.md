# Testing

## On the computer: `make -C test`

No board and no SDK: the bridge's settings, pin checks, the choice of
hardware UART or PIO, the PIO frame (every format, every byte, parity),
the commands, and the console as a VT100 shows it (`toolbelt/test/vt.h`),
in each `ui` (134 checks); capture's SUMP protocol, trigger, samples back,
sample clock and console (195 checks, [capture.md](capture.md)); prog's
serprog against a modelled SPI flash, and its console (61 checks,
[prog.md](prog.md)); probe's CMSIS-DAP against a modelled SWD target, and
its console (106 checks, [probe.md](probe.md)); gen's PWM arithmetic and
counter checks (106, [gen.md](gen.md)); scope's trigger, measurements and
plot (41, [scope.md](scope.md)); usbhost's keyboard translation and
descriptors in words (131, [usbhost.md](usbhost.md)); whether Toolbelt
started a tool, from its flash (`lib/tbn/tbn_boot.h`, 12: the RP2040's
boot2, the RP2350's loop of boot blocks with and without Toolbelt's). The tests' VT100 is
Toolbelt's `test/vt.h` with any UTF-8 character taken as one cell
(`test/vtb.h`). Also each
board's defaults, for each tool, are checked to be valid and to run.

The RP2350 builds (Pico 2, Pico 2 W) are not in the emulator: rp2040js
has no RP2350. They are built by CI and covered by the host tests (each
tool's defaults on those boards, gen's frequency planning at 150 MHz); the
bench tests below apply to them as written for the Pico.

## In an emulator: `test/emu/run.sh`

The built Werkzeug tools in
[rp2040js](https://github.com/wokwi/rp2040js) (fetched at a pinned commit
into `test/emu/rp2040js`; Node 20 or later), with a USB host that opens
every serial port (`bridge-mcdc.ts`). rp2040js runs PIO on its own timer
and without clock dividers: the tests step the state machines on the
simulated clock instead (`emu-pio.ts`), so timing is as on the chip.

- **bridge-emu.ts**: port 1 (PIO) wired to port 4 (PIO) and data both
  ways, all 256 byte values; 9600 7E1 set from the computer; port 2 on
  UART0; the DTR and RTS pins; CTS holding and releasing data; the full
  screen after the terminal's answers; save, restart, the settings kept.
- **bridge-toolbelt.ts** (with `TOOLBELT_UF2=` Toolbelt's installer for the
  Werkzeug): a Toolbelt drive with `bridge.uf2` as the default app;
  Toolbelt starts it, and `toolbelt` goes back to Toolbelt's menu.
- **capture-emu.ts**: an 8-bit counter driven on the PMOD's pins, and SUMP
  as sigrok's driver speaks it: ID, metadata, a capture at 1 MHz, a
  two-stage trigger on a rising edge, 1 kHz (the PIO loop), a trigger at
  100 MHz after DMA went round the whole memory, settings through a restart.
- **capture-toolbelt.ts**: capture as Toolbelt's default app, its
  description in Toolbelt's list, and back.
- **prog-emu.ts**: an SPI flash modelled on the PMOD's pins, driven bit by
  bit by the PIO, and serprog as flashrom speaks it: the queries, the
  JEDEC ID, a 4 KB read, erase, program, read back, SCK's period, the
  pins let go, the console's `id`. **prog-toolbelt.ts**: from Toolbelt.
- **probe-emu.ts**: an SWD target modelled bit by bit on the IO header's
  pins (a DP, and a MEM-AP with RAM and a CPUID), and CMSIS-DAP packets as
  OpenOCD and probe-rs send them (the USB host keeps each bulk packet
  whole): DPIDR, power-up, the AP, the CPUID, RAM in blocks, WAIT, nRESET,
  SWCLK's period, one response per packet, `idcode`.
  **probe-toolbelt.ts**: from Toolbelt.
- **gen-emu.ts**: a wire from output A (PMOD 1) to the counter (PMOD 3):
  output A's frequency and duty measured on the pin, the counter's reading
  of it, `out a 10k 25` and the counter following, output B, `out b off`.
  rp2040js drops a PWM B input's edges (`&&` for `&`): the test corrects
  that function. **gen-toolbelt.ts**: from Toolbelt.
- **scope-emu.ts**: a signal on ADC0 (each conversion takes the signal's
  value at that moment): a 1 kHz square's measurements, the samples
  port's header and 1440 samples, the trigger at sample 360, the period
  in samples; a 2.5 kHz sine with a falling trigger at 2 V; 10 kS/s; the
  big view. **scope-toolbelt.ts**: from Toolbelt.
- usbhost is not in the emulator: rp2040js has no second core, and its
  USB host runs on core 1.

        cmake -B build/werkzeug -DTBN_BOARD=werkzeug && cmake --build build/werkzeug
        cmake -S toolbelt -B build/toolbelt -DTB_BOARD=werkzeug && cmake --build build/toolbelt
        TOOLBELT_UF2=build/toolbelt/toolbelt-werkzeug.uf2 test/emu/run.sh

CI runs all of this on every push.

## On the board

Not yet done. A first bench test for the bridge on a Werkzeug:

1. Install and open ACM0: the full screen; port 1 on, "Runs on PIO0".
2. Wire Pmod 2 to Pmod 3 (TX to RX). Open ACM1 and type: it comes back.
   Change the speed in the program (`picocom -b 9600`): still comes back.
3. Switch on port 2 (GPIO0 and 1, UART0), wire GPIO0 to Pmod 3 and Pmod 2
   to GPIO1: ACM1 and ACM2 talk to each other.
4. A real device: a Pmod with a UART, or a 3.3 V USB-serial adapter
   (crossed), at 115200 and at 1,000,000.
5. `S`, unplug, plug back in: the settings are back. From Toolbelt: `T`
   returns to its menu, and starting the bridge again keeps them.

And for capture:

1. Start it; on the console, `test gpio14` (channel 2 on the Werkzeug)
   and `testspeed 100k`.
2. PulseView: Openbench Logic Sniffer & SUMP, the second serial port,
   Scan: "Toolbench capture", 8 channels. 1 MHz, 10k samples, Run:
   channel 2 shows a 100 kHz square wave (5 samples high, 5 low).
3. A trigger on channel 2 = 1 after = 0 (two stages): the edge sits at
   the capture ratio's point. Raise the rate (10, 25, 50, 100 MHz) until
   triggered captures stop coming (that is the CPU's limit for triggers).
4. Without a trigger, 100 MHz, 196k samples: comes back whole.
5. A real signal: a UART at 115200 on the PMOD, the UART decoder.

And for prog, with a 3.3 V 25-series SPI flash on the PMOD's top row
(docs/prog.md, Wiring):

1. On the console, `:id`: the chip's JEDEC ID and maker.
2. `flashrom -p serprog:dev=/dev/ttyACM1`: flashrom finds the chip.
3. `-r a.bin` twice: the same file both times.
4. `-w` a file of random bytes, then `-r` and compare; `-E`, and `-r`
   gives all 0xFF.
5. `spispeed=1M`, `8M`, `24M`: up to which speed the reads still match
   with the wires used.

And for probe, with an ARM target on the IO header (docs/probe.md,
Wiring): an STM32 Blue Pill, an nRF52, or another Pico running anything
(the RP2040 needs a debugger's multi-drop selection: probe-rs or OpenOCD):

1. On the console, `:idcode` (not on an RP2040): the DPIDR, decoded.
2. `probe-rs list`: the probe; `probe-rs info`: the target's debug port
   and memory access port.
3. `probe-rs run --chip ...` (or `openocd ... -c "program x.elf verify
   reset exit"`): flashes and runs; `probe-rs attach`: halts, reads
   registers.
4. gdb through OpenOCD: breakpoints, stepping, memory.
5. `adapter speed` 1000, 4000, 10000 kHz: up to which speed it stays
   dependable with the wires used.

And for gen, with an oscilloscope (or capture on a second board):

1. Start it: PMOD 1 is 1 kHz, 50 %. Wire PMOD 1 to PMOD 3: the counter
   reads 1 kHz, 50 % high.
2. `out a 10k 25`, `out a 1m 50`, `out a 25m`: the oscilloscope and the
   counter agree with the status box.
3. `out b 2k`: PMOD 2. `bpin gpio18` (the slice of output A's GPIO19) at
   another frequency: the console refuses it.
4. A known oscillator (a crystal oscillator module) on PMOD 3: the
   counter's reading against its marking, with each gate.

And for scope, with gen on a second board (or a function generator):

1. ADC0 (IO 15) to GND, then to 3V3: min and max read 0.00 V and 3.30 V
   (within a few tens of mV).
2. A 1 kHz square from gen (or a PWM through an RC filter): 1 kHz, the
   waveform standing still with `trigger rising`; `W` the big view.
3. `cat /dev/ttyACM1`: the header, then 1440 samples, again and again.
4. `rate 500k` with a 20 kHz signal; `rate 1k` with a 1 Hz one.

And for usbhost, on a Werkzeug:

1. Start it with the port's switch off: "no power". Switch it on: powered.
2. A USB keyboard: it shows ("keyboard"); open ACM1 and type: the text,
   Enter as set, arrows as escapes, Caps Lock, a held key repeating.
   `layout de` or `uk` with such a keyboard.
3. `I`: its descriptors. A mouse: its reports on the console; `port
   reports`: every report in hex on ACM1.
4. A flash drive, a hub with a keyboard and a mouse behind it, a
   high-speed device: each listed, with its name.
5. `uart 0`, `baud 115200`, a USB-serial adapter's RX on IO 1: the typing
   arrives there too.
6. `S` with a keyboard plugged in: the settings kept, and the keyboard
   still types afterwards.
