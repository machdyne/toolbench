# Changes

## 1.0 (2026-12)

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
- The console's menu is Toolbelt's (lib/tbui, from the toolbelt submodule):
  the same looks, themes and terminal detection.
