# usbhost: the Werkzeug's USB-A port as a USB host

The Werkzeug has a USB-A port for a device. usbhost makes it a USB host:
plug something in and the console shows what it is (its IDs, its name, its
class, every interface and endpoint); plug a USB keyboard in and its
typing comes out of the second serial port, and a UART pin if one is set,
as a terminal's keyboard would send it. A USB keyboard for a
microcontroller or an old computer with only a serial port, or a quick
look at what a USB gadget says it is.

**Werkzeug only**: the Pico has no USB-A port.

**Status: 1.0, experimental: tested on the computer only** (below), not
yet on a board with real devices; the bench test is in
[testing.md](testing.md).

## Using it

1. Copy `usbhost-werkzeug.uf2` into the Toolbelt drive's `apps/` and start
   it (or drop it onto RPI-RP2, or RP2350 on a Pico 2, on its own).
2. Two serial ports appear: the console (ACM0) and the keyboard (ACM1).
3. **Switch the port's power on**: the switch by the USB-A port connects
   its VBUS to 5 V. The console says when the port has no power.
4. Plug a device in. It shows in the console's box, one line each:

        USB-A port: powered, 1 device
          1  046d:c52f  low   Logitech USB Receiver: keyboard, mouse

   **I** shows each device in detail: its descriptors, decoded:

        Device 1: 046d:c52f, low speed, USB 2.00, release 22.00
          Logitech / USB Receiver
          configuration 1: 2 interfaces, 98 mA, bus-powered, remote wakeup
            interface 0: keyboard (03/01/01), 1 endpoint
              HID 1.11, a 59-byte report descriptor
              endpoint 0x81: interrupt in, 8 bytes, every 10 ms
            ...

5. With a keyboard: open the second port (`picocom /dev/ttyACM1`) and
   type. What was typed last also shows on the console ("Typed: ...").

**Warning** (from the Werkzeug's README): do not connect the USB-A port to
a computer with a male-to-male cable while its VBUS is switched on.

## The keyboard

Its typing is sent as a terminal's keyboard sends it, in UTF-8:

- letters, digits, punctuation: as the layout puts them (US, UK, German);
  Shift, Caps Lock, AltGr;
- Enter: CR, LF or CR LF (a setting); Backspace: BS (0x08); Tab; Esc;
- arrows, Home, End, Insert, Delete, Page Up and Down, F1-F12: VT100
  escape sequences (`ESC [ A`, ...);
- Ctrl and a letter: its control code (Ctrl+C is 0x03); Alt and a key: ESC,
  then the key;
- a held key repeats (after 0.5 s, 30 times a second), unless `repeat off`.

The keyboard is read in its boot protocol (the simple one every keyboard
has), so special keys of its own (media keys) are not seen. Keyboards
behind a hub work too, up to four devices.

**A UART too**: `uart 0` sends the typing out of GPIO0 (the IO header's
pin 1) as well, at the baud rate set (`baud 9600`), 8N1, 3.3 V. Connect
it to the other side's RX, and the grounds. Any UART TX pin works: 0, 4,
8, 12, 16, 20, 24, 28 (the board's own excepted).

**Reports**: `port reports` sends every HID report (keyboards, mice,
anything HID) to the second port in hex, one a line, instead of the
typing, for looking at what a device sends:

    1.0 keyboard: 02 00 04 00 00 00 00 00
    1.1 mouse: 01 03 ff 00

A mouse's last report also shows on the console, in words.

## Settings (on the console, ACM0)

| Setting | Command | |
|---|---|---|
| Port 2 | `port text`, `port reports`, `port off` | what the second serial port gets |
| Layout | `layout us`, `layout uk`, `layout de` | the keyboard's |
| Enter | `enter cr`, `enter lf`, `enter crlf` | what Enter sends |
| UART TX | `uart 0`, `uart none` | the typing out of a UART's TX pin too |
| Baud | `baud 115200` | the UART's |
| Repeat | `repeat on`, `repeat off` | a held key repeats |

The same keys as every Toolbench tool (`S` keeps the settings, `?` the
keys); `I` the devices in detail.

## How it works

Two cores, two USB stacks (both TinyUSB). Core 0 runs the RP2040's own
USB as a device (the two serial ports), the console, the keyboard's
translation and the UART. Core 1 runs the USB-A port as a host, in PIO,
with [Pico-PIO-USB](https://github.com/sekigon-gonnoc/Pico-PIO-USB): it
enumerates what is plugged in (hubs too), reads each device's
descriptors, and receives HID reports. The cores share a table of the
devices and a queue of reports. Pico-PIO-USB needs clk_sys at 120 MHz
(a multiple of 12 MHz), so usbhost runs there; it uses PIO 0 and 1 and
DMA channel 0.

The port is full and low speed (12 and 1.5 Mbit/s): high-speed devices
work at full speed, as they must.

**Keeping the settings (S)** writes the flash, which pauses core 1 (it
runs from the flash) for about 50 ms: the port sends no frames meanwhile,
and a device may take that as a suspend. It should wake at the next frame
and carry on; not yet checked on a board (if a device stops, plug it in
again).

**Pins (Werkzeug)**: D- GPIO23, D+ GPIO24, VBUS status GPIO22 (high when
the switch gives the port 5 V), GPIO25 the D+ pull-up resistor for device
mode (left floating here).

## USB

2E8A:1025, product "Toolbench usbhost", as the other tools (device
release `0x2Mmm`); two serial ports (CDC ACM): the console ("Toolbench
usbhost console") and the keyboard ("Toolbench usbhost keyboard").

## How it was tested

- **Host tests** (`make -C test`, 131 checks): the keyboard's reports as
  typing in the three layouts (Shift, Caps Lock, AltGr, Ctrl, Alt,
  arrows and function keys, Enter's three forms, two keys at once,
  rollover, repeats), a mouse's reports in words, the hex report lines,
  string descriptors (UTF-16), the descriptors of a keyboard-and-mouse
  receiver, a flash drive and a hub in words, the console on a VT100: the
  status, the detail page, the settings, the UART pin checks.
- **Not in the emulator**: rp2040js has no second core, and usbhost's host
  runs there.
- Not yet: on a Werkzeug with real devices.
