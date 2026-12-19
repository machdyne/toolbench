# Testing

## On the computer: `make -C test`

No board and no SDK: the bridge's settings, pin checks, the choice of
hardware UART or PIO, the PIO frame (every format, every byte, parity),
the commands, and the console as a VT100 shows it (`toolbelt/test/vt.h`),
in each `ui`. Also each board's defaults are checked to be valid and to
run. 134 checks.

## In an emulator: `test/emu/run.sh`

The built `bridge-werkzeug.uf2` in
[rp2040js](https://github.com/wokwi/rp2040js) (fetched at a pinned commit
into `test/emu/rp2040js`; Node 20 or later), with a USB host that opens all
five serial ports:

- **bridge-emu.ts**: port 1 (PIO) wired to port 4 (PIO) and data both
  ways, all 256 byte values; 9600 7E1 set from the computer; port 2 on
  UART0; the DTR and RTS pins; CTS holding and releasing data; the full
  screen after the terminal's answers; save, restart, the settings kept.
  rp2040js runs PIO on its own timer and without clock dividers: the test
  steps the state machines on the simulated clock instead, so the UARTs run
  at their real bit timing.
- **bridge-toolbelt.ts** (with `TOOLBELT_UF2=` Toolbelt's installer for the
  Werkzeug): a Toolbelt drive with `bridge.uf2` as the default app;
  Toolbelt starts it, and `toolbelt` goes back to Toolbelt's menu.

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
