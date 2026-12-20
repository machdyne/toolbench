/*
 * Toolbench usbhost: its settings and its console's part (usbhost.h).
 */

#include <stdio.h>
#include <string.h>
#include "usbhost.h"

static const char *const port_c[] = { "text", "reports", "off", NULL };
static const char *const port_s[] = { "typed text", "HID reports (hex)", "off", NULL };
static const char *const layout_c[] = { "us", "uk", "de", NULL };
static const char *const layout_s[] = { "US", "UK", "German", NULL };
static const char *const enter_c[] = { "cr", "lf", "crlf", NULL };
static const char *const enter_s[] = { "CR", "LF", "CR LF", NULL };
static const char *const onoff_c[] = { "off", "on", NULL };
static const int32_t baud_steps[] = { 1200, 2400, 4800, 9600, 19200, 38400, 57600, 115200, 230400, 460800,
                                      921600, 1000000, -1 };

void uh_cfg_defaults(struct uh_cfg *c) {
	*c = uh_defaults;
	c->magic = UH_MAGIC;
	c->version = UH_VERSION;
	c->size = sizeof *c;
}

int uh_cfg_valid(const struct uh_cfg *c) {
	return c->magic == UH_MAGIC && c->version == UH_VERSION && c->size == sizeof *c && c->port >= 0 &&
	       c->port <= 2 && c->layout >= 0 && c->layout < UH_LAYOUTS && c->enter >= 0 && c->enter <= 2 &&
	       c->uart_tx >= -1 && c->uart_tx <= 29 && c->baud >= 300 && c->baud <= 3000000 && c->repeat >= 0 &&
	       c->repeat <= 1;
}

int uh_uart_of_tx(int g) {
	if (g < 0 || g > 29) return -1;
	switch (g & 15) {           /* TX: GPIO 0, 12, 16, 28 (UART0); 4, 8, 20, 24 (UART1) */
	case 0: case 12: return 0;
	case 4: case 8: return 1;
	default: return -1;
	}
}

const char *uh_check(const struct uh_cfg *c, char *buf, int n) {
	if (c->uart_tx >= 0) {
		if (tbn_board.reserved >> c->uart_tx & 1) {
			snprintf(buf, (size_t)n, "uart: GPIO%d is the board's own", (int)c->uart_tx);
			return buf;
		}
		if (uh_uart_of_tx(c->uart_tx) < 0) {
			snprintf(buf, (size_t)n, "uart: GPIO%d is no UART's TX (0, 4, 8, 12, 16, 20, 24, 28 are)", (int)c->uart_tx);
			return buf;
		}
	}
	return NULL;
}

static const char *check(void *app, char *buf, int n) { return uh_check(((struct uh_app *)app)->cfg, buf, n); }

static int ndevs(const struct uh_app *a) {
	int k = 0;
	for (int i = 0; i < UH_DEVS; i++) k += a->devs[i].used;
	return k;
}

void uh_status_lines(void *app, char lines[][TBN_LINE], int max) {
	struct uh_app *a = app;
	const struct uh_cfg *c = a->cfg;
	int r = 0;
	if (max < 4) return;
	if (a->vbus == 0)
		snprintf(lines[r++], TBN_LINE, "USB-A port: no power (VBUS off: the switch by the port turns it on)");
	else
		snprintf(lines[r++], TBN_LINE, "USB-A port:%s %d device%s", a->vbus == 1 ? " powered," : "", ndevs(a),
		         ndevs(a) == 1 ? "" : "s");
	int shown = 0;
	for (int i = 0; i < UH_DEVS && r < max - 3; i++) {
		if (!a->devs[i].used) continue;
		snprintf(lines[r], TBN_LINE, "  ");
		uh_dev_line(&a->devs[i], lines[r] + 2, TBN_LINE - 2);
		r++;
		shown++;
	}
	if (!shown) snprintf(lines[r++], TBN_LINE, "  (nothing plugged in)");
	r++;
	if (a->typed[0]) snprintf(lines[r++], TBN_LINE, "Typed: %s", a->typed);
	else if (c->port == UH_PORT_OFF && c->uart_tx < 0) snprintf(lines[r++], TBN_LINE, "Typing goes nowhere (port off, no uart)");
	else snprintf(lines[r++], TBN_LINE, "Typing on a keyboard here goes to the %s%s", c->port == UH_PORT_TEXT ? "second serial port" : "",
	              c->uart_tx >= 0 ? (c->port == UH_PORT_TEXT ? " and the UART" : "UART") : "");
	if (r < max && a->mouse[0]) snprintf(lines[r++], TBN_LINE, "Mouse: %s", a->mouse);
	if (r < max) snprintf(lines[r++], TBN_LINE, "I: the devices in detail");
}

void uh_typed(struct uh_app *a, const char *t, int len) {
	char v[72];
	uh_visible(t, len, v, sizeof v);
	int have = (int)strlen(a->typed), add = (int)strlen(v), keep = (int)sizeof a->typed - 1 - add;
	if (keep < 0) keep = 0;
	if (have > keep) {
		/* drop from the front, on a character's start */
		int cut = have - keep;
		while (cut < have && (a->typed[cut] & 0xC0) == 0x80) cut++;
		memmove(a->typed, a->typed + cut, (size_t)(have - cut + 1));
		have -= cut;
	}
	memcpy(a->typed + have, v, (size_t)add + 1);
}

void uh_page(struct uh_app *a) {
	int at = 0, max = (int)sizeof a->page;
	a->page[0] = 0;
	for (int i = 0; i < UH_DEVS; i++) {
		if (!a->devs[i].used) continue;
		if (at) at += snprintf(a->page + at, (size_t)(max - at), "\r\n");
		at += uh_dev_detail(&a->devs[i], a->page + at, max - at);
		if (at >= max - 1) break;
	}
	if (!at) snprintf(a->page, sizeof a->page, "Nothing is plugged into the USB-A port.\r\n");
	snprintf(a->page_title, sizeof a->page_title, "USB devices (any key: back)");
}

static int command(void *app, struct tbn_form *f, const char *cmd, const char *arg, enum tbn_act *act) {
	struct uh_app *a = app;
	(void)arg;
	*act = TBN_ACT_NONE;
	if (strcmp(cmd, "i") && strcmp(cmd, "info")) return 0;
	uh_page(a);
	tbn_form_page(f, a->page_title, a->page);
	return 1;
}

static struct tbn_field fields[6];

static const char help[] =
	"Toolbench usbhost: the USB-A port as a USB host. The switch by the port\r\n"
	"powers it (VBUS). What is plugged in shows below; I: in detail.\r\n"
	"  port text      typing on a USB keyboard: the second serial port\r\n"
	"  port reports   every HID report there, in hex\r\n"
	"  layout us|uk|de, enter cr|lf|crlf, repeat on|off\r\n"
	"  uart 0         the typing out of a UART TX pin too; baud 115200\r\n";

struct tbn_tool uh_tool = {
	.name = "usbhost",
	.what = "USB host (the USB-A port)",
	.fields = fields,
	.nfields = 6,
	.help = help,
	.check = check,
	.status_title = "USB",
	.status = uh_status_lines,
	.command = command,
	.form_rows = 3,
	.keys = "iI",
};

void uh_console_bind(struct uh_cfg *c, const char *version) {
	fields[0] = (struct tbn_field){ "port", "Port 2", TBN_CHOICE, (int *)&c->port, 0, 2, port_c, port_s, NULL, NULL };
	fields[1] = (struct tbn_field){ "layout", "Layout", TBN_CHOICE, (int *)&c->layout, 0, UH_LAYOUTS - 1, layout_c, layout_s, NULL, NULL };
	fields[2] = (struct tbn_field){ "enter", "Enter", TBN_CHOICE, (int *)&c->enter, 0, 2, enter_c, enter_s, NULL, NULL };
	fields[3] = (struct tbn_field){ "uart", "UART TX", TBN_PIN, (int *)&c->uart_tx, -1, 29, NULL, NULL, NULL, NULL };
	fields[4] = (struct tbn_field){ "baud", "Baud", TBN_NUMBER, (int *)&c->baud, 300, 3000000, NULL, NULL, baud_steps, NULL };
	fields[5] = (struct tbn_field){ "repeat", "Repeat", TBN_CHOICE, (int *)&c->repeat, 0, 1, onoff_c, NULL, NULL, NULL };
	uh_tool.board = tbn_board.name;
	uh_tool.reserved = tbn_board.reserved;
	uh_tool.labels = tbn_board.labels;
	uh_tool.version = version;
}
