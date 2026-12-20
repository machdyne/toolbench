/*
 * Toolbench usbhost: the Werkzeug's USB-A port as a USB host (docs/usbhost.md).
 * What is plugged in, its descriptors in words, and a USB keyboard's typing
 * as text on the second serial port (and a UART pin, if set). Its settings,
 * the keyboard's translation, the descriptors' text and the console's part:
 * no hardware in here (the host tests run it).
 */

#ifndef USBHOST_H
#define USBHOST_H

#include <stdint.h>
#include "tbn_form.h"
#include "tbn_board.h"

#define UH_MAGIC 0x31484254u           /* "TBH1" */
#define UH_VERSION 1
#define UH_DEVS 5                       /* devices at once, hubs included */
#define UH_CFG_MAX 512                  /* a configuration descriptor kept, bytes */

enum { UH_PORT_TEXT, UH_PORT_REPORTS, UH_PORT_OFF };
enum { UH_LAYOUT_US, UH_LAYOUT_UK, UH_LAYOUT_DE, UH_LAYOUTS };
enum { UH_ENTER_CR, UH_ENTER_LF, UH_ENTER_CRLF };

struct uh_cfg {
	uint32_t magic;
	uint16_t version, size;
	int32_t port;           /* what the second serial port gets: UH_PORT_ */
	int32_t layout;         /* the keyboard's: UH_LAYOUT_ */
	int32_t enter;          /* what Enter sends: UH_ENTER_ */
	int32_t uart_tx;        /* typed text also out of a UART TX pin, or -1 */
	int32_t baud;
	int32_t repeat;         /* 1: a held key repeats */
	uint8_t ui, theme;
	uint8_t pad[2];
};

/* the board's defaults: apps/usbhost/board_NAME.c */
extern const struct uh_cfg uh_defaults;
/* the board's USB-A port: D+ (D- is the pin below it), VBUS status (-1: none),
 * the D+ pull-up pin to leave floating (-1: none) */
extern const int uh_pin_dp, uh_pin_vbus, uh_pin_pullup;

void uh_cfg_defaults(struct uh_cfg *c);
int uh_cfg_valid(const struct uh_cfg *c);
const char *uh_check(const struct uh_cfg *c, char *buf, int n);
/* the UART a TX pin belongs to (0, 1), or -1 */
int uh_uart_of_tx(int g);

/* ---- a keyboard (boot protocol reports: modifiers, 0, six keys) ---- */

struct uh_kbd {
	uint8_t keys[6];        /* held, from the last report */
	uint8_t mods;
	uint8_t caps;           /* Caps Lock on */
	uint8_t rkey;           /* the key that repeats (0: none) */
	uint32_t rwait;         /* ms until it next repeats */
};

/* a report in, its typing out (UTF-8: VT100 keys as escapes); the bytes */
int uh_kbd_report(struct uh_kbd *k, const struct uh_cfg *c, const uint8_t *r, int len, char *out, int n);
/* time passing (ms): a held key's repeats */
int uh_kbd_tick(struct uh_kbd *k, const struct uh_cfg *c, uint32_t ms, char *out, int n);

/* a boot mouse report in words: "left, x +3 y -1, wheel +1" */
void uh_mouse_text(const uint8_t *r, int len, char *s, int n);
/* a report as a line for the second port: "2.0 keyboard: 00 00 04 00 ..\r\n" */
int uh_report_line(int addr, int inst, int proto, const uint8_t *r, int len, char *s, int n);
/* typed bytes as they show on the console: ^M for control, ESC[A as "<up>" */
void uh_visible(const char *in, int len, char *s, int n);

/* ---- a device, as read by the host ---- */

struct uh_dev {
	uint8_t used, addr, speed;      /* speed: 0 full, 1 low, 2 high (tusb_speed_t) */
	uint8_t ready;                  /* 1: its descriptors are read; 2: they could not be */
	uint8_t dev[18];                /* its device descriptor */
	uint16_t cfg_len;
	uint8_t cfg[UH_CFG_MAX];        /* its first configuration, as much as fits */
	char mfr[64], prod[64], serial[48];     /* UTF-8 */
};

/* a string descriptor (UTF-16LE) as UTF-8 */
void uh_utf16(const uint8_t *desc, int len, char *s, int n);
/* a class in words: "HID (keyboard)", "mass storage", "hub" */
const char *uh_class_name(int cls, int sub, int proto, char *s, int n);
/* a device in one line: "1  046d:c52f  low   Logitech USB Receiver: keyboard, mouse" */
void uh_dev_line(const struct uh_dev *d, char *s, int n);
/* a device in detail: lines (\r\n), into out; the bytes */
int uh_dev_detail(const struct uh_dev *d, char *out, int max);

/* ---- the console ---- */

struct uh_app {
	struct uh_cfg *cfg;
	struct uh_dev devs[UH_DEVS];
	int vbus;               /* 1: the port is powered; -1: not known */
	char typed[72];         /* the last typing, as shown (uh_visible) */
	char mouse[64];         /* the last mouse report, in words */
	int reports;            /* reports seen */
	char page[30 * TBN_LINE];
	char page_title[TBN_LINE];
};

extern struct tbn_tool uh_tool;
void uh_console_bind(struct uh_cfg *c, const char *version);
void uh_status_lines(void *app, char lines[][TBN_LINE], int max);
void uh_page(struct uh_app *a);
/* typing to remember for the status: as shown, the last of it */
void uh_typed(struct uh_app *a, const char *t, int len);

#endif
