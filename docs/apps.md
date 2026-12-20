# Writing a tool

A tool is a folder in `apps/` with a `CMakeLists.txt`; the top-level
`CMakeLists.txt` adds it (`add_subdirectory(apps/NAME)`) and builds it for
every board. `apps/bridge/` is the example to copy.

## What a tool should do

- **Stay under 252 KB** (258,048 bytes of `.bin`): its settings live at
  252 KB. The build checks (`tools/size_check.cmake`).
- **Have a console** on its first USB serial port (ACM0), built on Toolbelt's
  `lib/tbui`, so every tool looks and is driven alike: the same keys
  (`S` save, `R` revert, `D` defaults, `T` Toolbelt, `B` bootloader, `L`
  redraw, `?` help, `:` command), the same `ui` and `theme` commands, and
  every key also a typed command, for scripts.
- **Use USB ID 2E8A:1025** with device release `TBN_USB_BCD` (`0x2Mmm`),
  manufacturer "Machdyne", the product "Toolbench NAME", and the flash's
  unique ID as the serial number. Name every interface.
- **Name itself and say what it is:** `pico_set_program_name(... "Toolbench
  NAME")`, `pico_set_program_version(... "${TBN_VERSION}")`, a description
  that says what the tool does ("USB to UART bridge: up to 4 serial ports,
  on any pins", not "Toolbench bridge"), the URL of its doc, and feature
  lines saying how to use it (`bi_program_feature`). Toolbelt 1.4 shows the
  description under its list and the rest on the app's about page (`A`);
  `picotool info` shows them too. See Toolbelt's docs/apps.md, "Saying what
  an app is", and `apps/bridge/main.c`. A hammer on the toolbench should
  look like a hammer.

## lib/tbn: Toolbench's own

| | |
|---|---|
| `tbn_store_load(magic, buf, n)` | the tool's settings, if kept (`magic` tells tools apart) |
| `tbn_store_save(magic, buf, n)` | keep them (erases and writes one 4 KB sector) |
| `tbn_toolbelt_present()` | started by Toolbelt? (from the flash: the RP2040's boot2, the RP2350's boot blocks; `tbn_boot.h`) |
| `tbn_back_to_toolbelt()` | restart into Toolbelt's menu, held open |
| `tbn_bootloader()` | restart into the RP2040's USB bootloader |

The store is the 4 KB at 0x3F000, declared to `picotool` (and so to
Toolbelt, which keeps it) as "Toolbench settings". One tool's settings
replace another's: a tool that finds another magic starts from defaults.

## lib/tbn/tbn_form: a settings console in a few lines

Most tools' settings are one form: a list of settings, and a box saying
what the tool is doing. `tbn_form.h` draws and drives that on Toolbelt's
screen (every key and command of the bridge's console, plain text for
scripts, `ui` and `theme`). A tool gives it its fields (a choice, a
number, a pin), a check that says why a combination cannot work (such
values are not taken, and Left and Right step over them), and a function
that writes the status lines. `apps/capture/console.c` is the example.

What else a tool can ask of the form (`struct tbn_tool`):

- `form_rows`: fewer rows of settings (1 to 6), leaving the status box
  the rest of the screen (scope's plot, usbhost's devices).
- `keys`: letters of its own ("wW"), sent to its `command` as one-letter
  commands, as the form's own keys are (`D`, `S`, ... are taken).
- Status lines of up to `TBN_LINE` bytes, in UTF-8: shown as they are on
  a full screen with UTF-8, with `?` for each character elsewhere.
- A page of its own over the whole screen: `tbn_form_page(f, title,
  text)` (lines ended `\r\n`; Up and Down scroll it, any other key goes
  back), `tbn_form_page_changed(f)` to redraw it with new text,
  `tbn_form_page_shown(f, text)` to ask whether it is still up. scope's
  big view and usbhost's device details are pages.

## lib/tbn/tbn_board.h: the board

`lib/tbn/boards/NAME.c` says the board's name, the GPIOs it keeps for
itself and where each GPIO is on it ("PMOD 2"); the build picks the one
for `TBN_BOARD`. A tool's own defaults per board stay in the tool
(`apps/capture/board_NAME.c`).

## lib/tbui: the console (from the toolbelt submodule)

No hardware in it: give it an output function, the time, and the bytes the
console receives.

    tbui_init(&t, out, ctx);           /* out(ctx, s): write to ACM0 */
    t.theme = ...;                     /* from the tool's settings */

    /* each byte from ACM0: up to two keys */
    int keys[2], n = tbui_byte(&t, c, keys);
    /* every loop: the time; a lone Esc becomes a key after TBUI_ESC_MS */
    if (tbui_tick(&t, now_ms, &key)) ...
    /* the terminal answered (TBUI_EV_DECIDED) or didn't (TBUI_EV_SILENT) */
    switch (tbui_event(&t)) ...

`t.ui` is what is drawn: `TBUI_FULL`, `TBUI_BASIC` or `TBUI_PLAIN`. For
the setting `auto`, call `tbui_probe` once a terminal has opened the port
(DTR on) and `TBUI_SETTLE_MS` have passed: it asks the terminal what it
can show, and `tbui_event` then says it decided (`t.ui` set from the
answers) or that nothing answered. `apps/bridge/menu.c` does exactly this.

Drawing: `tbui_begin`, then `tbui_title`, boxes (`tbui_box_top`,
`_left`, `_right`, `_bottom`, `_text`), `tbui_at`, `tbui_sgr` with a
colour role (`TBUI_BODY`, `TBUI_SEL`, `TBUI_ERR`, …), `tbui_put`,
`tbui_message`, `tbui_command` and `tbui_footer`, then `tbui_end`.
Everything is buffered and goes out in one piece, so the screen never
flickers. `tbui_leave` restores the terminal. With `t.ui == TBUI_PLAIN`,
draw nothing: print lines.

`apps/bridge/menu.c` is a whole console: a state machine that takes keys
and returns actions for `main.c` to do, so the host tests can drive it
without a board.

## A board

Each tool needs a file for each board it runs on if it has per-board
defaults (the bridge: `apps/bridge/board_NAME.c`). A new board is
`boards/NAME.cmake` (`TBN_BOARD_NAME`, `TBN_PICO_BOARD`, the LEDs) and one
such file per tool. CI finds boards by their `.cmake` file.

## Tests

Put the tool's logic in files that build on the host (no SDK), and test
them in `test/` (`make -C test`). Then an emulator test in `test/emu/`:
see [testing.md](testing.md).
