/*
 * Toolbench: a tool's console on its first serial port (ACM0), for tools
 * whose settings are one form: capture, and the tools after it. The
 * bridge, with its four ports, has its own (apps/bridge/menu.c); both look
 * and work the same, on Toolbelt's screen (lib/tbui).
 *
 *    1  TOOLBENCH  capture 1.0 · Werkzeug · logic analyzer
 *    2  ─────────────────────────────────────────── (the rule)
 *    4  ┌ Settings ────────────────────────────────────────────────┐
 *  5-10 │  Channels  8              Test signal  off   (two columns) │
 *   11  └──────────────────────────────────────────────────────────┘
 *   12  ┌ <status title> ──────────────────────────────────────────┐
 * 13-19 │  the tool's lines: what it is doing, how to use it        │
 *   20  └──────────────────────────────────────────────────────────┘
 *   22  (messages)
 *   23  > (typed commands)
 *   24  the keys
 *
 * A state machine with no hardware in it, like Toolbelt's menu: the
 * firmware feeds it time, bytes and a terminal opening, and does what it
 * returns. Settings are kept valid: a change the tool's check refuses is
 * not made (Left and Right step over such values), and says why.
 *
 * Keys: Up/Down a setting, Left/Right (+, -) change it, Space the next
 * value, digits and Enter type a number or a pin; S save, R revert, D
 * defaults, T Toolbelt, B bootloader, L redraw, ? help, : a command.
 * Commands (for scripts, or after :): NAME VALUE for any setting (its
 * key, e.g. `channels 16`, `first gpio12`, `test off`), show, save, load,
 * defaults, toolbelt, bootloader, help, ui, theme.
 */

#ifndef TBN_FORM_H
#define TBN_FORM_H

#include <stdint.h>
#include "tbui.h"

enum tbn_kind {
	TBN_CHOICE,             /* one of choices[] (their names are also the commands' words) */
	TBN_NUMBER,             /* min..max; Left/Right step through steps[] if given */
	TBN_PIN,                /* a GPIO (0-29, not the board's own), or none (-1) if min < 0 */
};

struct tbn_field {
	const char *key;        /* its command word: "channels" */
	const char *label;      /* on the screen: "Channels" */
	int kind;
	int *val;
	int min, max;
	const char *const *choices;     /* TBN_CHOICE: names, NULL-ended */
	const char *const *shown;       /* TBN_CHOICE: what the screen says, or NULL (the names) */
	const int32_t *steps;           /* TBN_NUMBER: values for Left/Right, ended by -1 */
	const char *unit;               /* TBN_NUMBER: after the value ("Hz") */
};

enum tbn_act {
	TBN_ACT_NONE,
	TBN_ACT_APPLY,          /* a setting changed: run it */
	TBN_ACT_SAVE,           /* keep the settings (flash) */
	TBN_ACT_LOAD,           /* back to the kept settings */
	TBN_ACT_DEFAULTS,       /* the board's defaults (not kept until SAVE) */
	TBN_ACT_TOOLBELT,       /* back to Toolbelt's menu */
	TBN_ACT_BOOTLOADER,     /* the RP2040's own bootloader */
};

#define TBN_FORM_ROWS 6                 /* setting rows: up to 12 settings (a tool can ask for fewer) */
#define TBN_STATUS_MAX 14               /* the status box's lines, at most (fewer setting rows: more) */
#define TBN_STATUS_ROWS 7               /* with TBN_FORM_ROWS setting rows */
#define TBN_LINE 256                    /* a status or page line: UTF-8 (a full screen's 72 columns) */
#define TBN_BURST_MS 120

struct tbn_form;

struct tbn_tool {
	const char *name;       /* "capture" */
	const char *what;       /* the title's third field: "logic analyzer" */
	const char *version;
	const char *board;      /* the board's name */
	uint32_t reserved;      /* GPIOs the board keeps */
	const char *const *labels;      /* 30 pin names on the board ("PMOD 2"), or NULL */
	const struct tbn_field *fields;
	int nfields;
	const char *help;       /* the tool's part of the help page (lines end \r\n), or NULL */
	/* whether the settings can run: NULL, or why not (static or in buf) */
	const char *(*check)(void *app, char *buf, int n);
	/* the status box: its title, and its lines (max of them: TBN_STATUS_ROWS
	 * unless form_rows is set). A line may hold UTF-8 (shown as is on a
	 * full screen, as ? elsewhere): `max` lines of TBN_LINE bytes */
	const char *status_title;
	void (*status)(void *app, char lines[][TBN_LINE], int max);
	int form_rows;          /* setting rows (1-6; 0: 6); fewer leave the status box more */
	const char *keys;       /* keys of its own, sent to `command` as one-letter commands ("w") */
	/* a command the form does not know: 1 if it was the tool's */
	int (*command)(void *app, struct tbn_form *f, const char *cmd, const char *arg, enum tbn_act *act);
};

struct tbn_form {
	struct tbui t;
	void (*out)(void *ctx, const char *s);
	void *ctx;
	const struct tbn_tool *tool;
	void *app;
	uint8_t *ui, *theme;    /* in the tool's settings */
	int toolbelt;           /* started by Toolbelt: T goes back */
	int want;
	int field;
	char num[12];
	int nnum;
	char line[80];
	int nline;
	int pending;
	uint32_t pending_ms;
	int prev;
	char msg[100];
	int msg_err;
	const char *page_title, *page;
	int page_top;
	char helptext[2048];
	unsigned dirty;
	char title[64];
	uint32_t status_ms;
};

void tbn_form_init(struct tbn_form *f, const struct tbn_tool *tool, void *app,
                   uint8_t *ui, uint8_t *theme, int toolbelt,
                   void (*out)(void *ctx, const char *s), void *ctx);
void tbn_form_terminal(struct tbn_form *f);         /* a terminal opened the console */
enum tbn_act tbn_form_key(struct tbn_form *f, char c);
enum tbn_act tbn_form_tick(struct tbn_form *f, uint32_t ms);
/* the settings or the status changed elsewhere: draw them */
void tbn_form_changed(struct tbn_form *f);
void tbn_form_status(struct tbn_form *f);
void tbn_form_message(struct tbn_form *f, const char *text, int err);
void tbn_form_leave(struct tbn_form *f);
/* a page over the form (as help is): the text's lines (\r\n), UTF-8 as for
 * status lines; any key but Up/Down goes back. The text stays the tool's:
 * after changing it, tbn_form_page_changed draws it again. */
void tbn_form_page(struct tbn_form *f, const char *title, const char *text);
void tbn_form_page_changed(struct tbn_form *f);
int tbn_form_page_shown(const struct tbn_form *f, const char *text);
/* a pin's name: "GPIO12 (PMOD 10)", "none" */
void tbn_pin_name(const struct tbn_tool *tool, int g, char *s, int n);

#endif
