# probe: a debug probe (CMSIS-DAP, SWD)

A debug probe for ARM Cortex-M chips (and others with an ARM debug port):
flash firmware, set breakpoints, read memory, through **OpenOCD**,
**probe-rs** or **pyOCD**, with gdb or an IDE on top. It speaks ARM's
CMSIS-DAP (version 2), the probe protocol those tools know without
configuration, over SWD.

**Status: 1.0, experimental: tested in an emulator only** (below), not yet
with a real target or with OpenOCD, probe-rs or pyOCD themselves; the
bench test is in [testing.md](testing.md).

## Using it

1. Copy `probe-werkzeug.uf2` (or `-pico`) into the Toolbelt drive's
   `apps/` and start it (or drop it onto RPI-RP2, or RP2350 on a Pico 2, on its own).
2. It appears as "Toolbench probe CMSIS-DAP": a serial port (its console)
   and the CMSIS-DAP interface.
3. Connect SWCLK, SWDIO, GND (and nRESET, if the target has one) to the
   target, and power the target.

        probe-rs list
        probe-rs info --protocol swd
        probe-rs run --chip STM32F103C8 firmware.elf
        openocd -f interface/cmsis-dap.cfg -c "transport select swd" -f target/stm32f1x.cfg
        pyocd list

**Linux**: the CMSIS-DAP interface is reached through USB directly, not a
serial port; probe-rs and OpenOCD need permission to open it. A udev rule:

    # /etc/udev/rules.d/99-toolbench.rules
    SUBSYSTEM=="usb", ATTR{idVendor}=="2e8a", ATTR{idProduct}=="1025", TAG+="uaccess"

(`sudo udevadm control --reload`, then plug the board in again.)
**Windows**: the probe asks for WinUSB itself (Microsoft OS 2.0
descriptors): no driver to install. **macOS**: nothing to do.

## Wiring

**3.3 V targets.** The pins are 3.3 V; connect the grounds.

**Werkzeug** (the default): the IO header, where JTAG's TCK and TMS are
for machprog and Machdyne's DirtyJTAG fork (SWD shares those pins on ARM
debug connectors):

| IO header | 1 | 3 | 4 |
|---|---|---|---|
| GPIO | 0 | 2 | 3 |
| SWD | SWCLK | nRESET | SWDIO |

**Raspberry Pi Pico**: the pins of Raspberry Pi's own debugprobe firmware on
a Pico: SWCLK GPIO2 (pin 4), SWDIO GPIO3 (pin 5), nRESET GPIO1 (pin 2).

Any other pins work: set them on the console. nRESET can be `none`.

**On an ARM 10-pin (Cortex debug) connector:** 2 SWDIO, 4 SWCLK, 10 nRESET,
3, 5, 9 GND, 1 VTref (the target's 3.3 V: do not connect it to the
board's).

## Settings (on the console, ACM0)

| Setting | Command | |
|---|---|---|
| SWCLK, SWDIO pin | `swclk gpio0`, `swdio gpio3` | different GPIOs, not the board's own |
| nRESET pin | `nreset gpio2`, `nreset none` | open drain: pulled low, or let go |
| Speed | `speed 1000` (kHz) | SWCLK until the debugger sets one: 10 to 24000 |

The same keys as every Toolbench tool (`S` keeps the settings, `?` the
keys). The status box shows the debugger at work (commands, SWD
transfers) and the target's DPIDR, decoded.

`:idcode` on the console reads the target's DPIDR without a debugger: a
first check of the wiring (a line reset, the JTAG-to-SWD switch, a read of
DP register 0). Targets with multi-drop SWD (the RP2040, the RP2350)
answer only once a debugger has selected them, so `idcode` gets no answer
from them; OpenOCD and probe-rs select them first.

The pins are let go (inputs, SWDIO pulled up) whenever no debugger is
connected.

## How it works

**USB**: a serial port (the console) and a vendor interface with two bulk
endpoints, named "CMSIS-DAP v2" (how the tools find it). CMSIS-DAP v2
works in packets, one command in, one response out: the interface has a
small USB driver of its own that keeps packets whole (TinyUSB's vendor
class would run them together into a stream). 64-byte packets (full-speed
USB), four in flight.

**SWD in PIO**: one PIO program clocks bits out (SWDIO driven, changing
with SWCLK low) or in (SWDIO let go, read at SWCLK's rising edge), up to
32 at a time; the CPU strings a transfer together from those: the request,
turnaround, ACK, data and parity, turnaround. SWCLK is clk_sys / (2 x the
divider): up to 31 MHz, the next speed down from what the debugger asks.

**CMSIS-DAP commands**: Info, HostStatus, Connect (SWD), Disconnect,
TransferConfigure, Transfer (with posted AP reads pipelined as the spec
says, WAIT retried, value matching), TransferBlock, TransferAbort,
WriteABORT, Delay, ResetTarget, SWJ_Pins, SWJ_Clock, SWJ_Sequence,
SWD_Configure, SWD_Sequence, ExecuteCommands, QueueCommands.

**Not supported**: JTAG, SWO (trace), the target UART that Raspberry
Pi's debugprobe also has, CMSIS-DAP v1 (HID), timestamps.

## USB

2E8A:1025, product "Toolbench probe CMSIS-DAP", as the other tools
(device release `0x2Mmm`); interface 0-1 the console (CDC ACM, "Toolbench
probe console"), interface 2 CMSIS-DAP ("CMSIS-DAP v2", endpoints 0x03 and
0x83); a BOS with Microsoft OS 2.0 descriptors (WinUSB, CMSIS-DAP's
interface GUID).

## How it was tested

- **Host tests** (`make -C test`, 106 checks): CMSIS-DAP against an SWD
  target modelled in C at the level of transfers (a DP, and a MEM-AP with
  RAM and a Cortex-M0+'s CPUID): every command's length worked out from
  its bytes, Info as the tools ask it, Connect, DPIDR, power-up, the AP's
  IDR, the CPUID, several posted AP reads in one Transfer, a DP read after
  an AP read, blocks written and read back, WAIT retried and given up on,
  FAULT, value matching, nRESET, sequences, several commands in one
  packet; the console.
- **Emulator** (`test/emu/probe-emu.ts`): the firmware in rp2040js with a
  USB host that sends CMSIS-DAP packets as OpenOCD and probe-rs do, and an
  SWD target modelled bit by bit on the pins: the line reset and switch to
  SWD, DPIDR, power-up, the AP's IDR, the CPUID through the MEM-AP, RAM
  written and read back in blocks with no parity or framing errors at the
  target, WAIT, nRESET, SWCLK's period as set, one response per packet,
  the console's `idcode`; and started from Toolbelt.
- Not yet: a real target, and OpenOCD, probe-rs or pyOCD themselves.
