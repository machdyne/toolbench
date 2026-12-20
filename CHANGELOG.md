# Changes

## 1.0 (2026-12)

- **The Raspberry Pi Pico 2 and Pico 2 W** (RP2350, Arm): every tool but
  usbhost, with the Pico's pins. gen from 9 Hz to 75 MHz there (150 MHz
  clk_sys); capture with 448 KB of sample memory. Settings are written
  where the flash really holds them when the boot ROM runs a tool mapped
  (address translation). A tool knows Toolbelt started it on the RP2350
  too (the boot ROM's loop of blocks leads to Toolbelt's, Toolbelt 1.5;
  `lib/tbn/tbn_boot.h`, host-tested). Built and host-tested; not yet run
  on a board.
- First release: **bridge**, its UART part. Up to four USB-to-UART ports
  (ACM1 to ACM4) beside a console (ACM0) with a full-screen menu, on any
  pins: the RP2040's two hardware UARTs where the pins allow, UARTs made in
  PIO otherwise. Speeds from 300 to 3,000,000 baud; 5 to 8 data bits, none,
  even or odd parity, 1 or 2 stop bits; RTS/CTS flow control; a DTR pin;
  breaks; the speed and format from the computer's program, or fixed.
  Settings kept in flash (and kept by Toolbelt's updates).
- Werkzeug: port 1 on the Pmod's top row as Pmod Type 3 (UART); port 4
  ready on the bottom row.
- It says what it is, in its own `.uf2`: Toolbelt 1.4's menu shows "USB to
  UART bridge: up to 4 serial ports, on any pins" under the list, and how
  to use it (which serial port is which, port 1's pins) on its about page.
- **capture**: a logic analyzer for PulseView and sigrok (their Openbench
  Logic Sniffer & SUMP driver): 8 or 16 channels on consecutive GPIOs
  (the Werkzeug's PMOD by default), every rate SUMP asks for up to
  100 MHz, 192 KB of samples, level triggers in up to four stages, a
  test signal on any pin. Its console is the shared settings screen
  (lib/tbn/tbn_form).
- **prog**: an SPI flash programmer for flashrom, through its serprog
  protocol: SPI mode 0 in PIO on any four pins (the Werkzeug's PMOD top
  row as a Pmod SPI port by default), reads and writes of any length
  streamed, the clock flashrom asks for, the pins let go when flashrom is
  not using them; the console reads a chip's JEDEC ID by itself.
- **probe**: a debug probe for OpenOCD, probe-rs and pyOCD: CMSIS-DAP v2
  over SWD, in PIO on any two pins (the Werkzeug's IO header, where
  JTAG's TCK and TMS are), nRESET, a vendor USB interface of its own that
  keeps CMSIS-DAP's packets whole, WinUSB on Windows without a driver;
  the console reads a target's DPIDR by itself.
- **gen**: a signal generator and frequency counter: two square waves on
  any pins (PWM, 8 Hz to 62.5 MHz, any duty), `out a 2.5k 25` to set one
  in a command; a counter on an odd GPIO (frequency, period, duty; a 0.1,
  1 or 10 s gate).
- **scope**: the ADC as a slow oscilloscope: up to 500 kS/s, 0 to 3.3 V,
  a trigger with hysteresis (auto, rising, falling, none), measurements,
  the waveform drawn on the console (Braille on a full screen with UTF-8)
  and a big view (`W`); each capture as text (mV) on the second serial
  port.
- **usbhost** (Werkzeug): the USB-A port as a USB host (Pico-PIO-USB on
  core 1, a submodule in `lib/pico-pio-usb`): each device plugged in, its
  descriptors in words (`I`); a USB keyboard's typing (US, UK, German;
  VT100 keys; repeats) on the second serial port and a UART pin; HID
  reports in hex.
- The settings console (lib/tbn/tbn_form): fewer setting rows for a taller
  status box, keys of a tool's own, UTF-8 status lines of any length, and
  a page of the tool's own over the whole screen.
- The bridge: a port's interrupts start only once the port is running.
- The console's menu is Toolbelt's (lib/tbui, from the toolbelt submodule):
  the same looks, themes and terminal detection.
