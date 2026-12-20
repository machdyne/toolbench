/*
 * Toolbench bridge: the console (menu.h).
 *
 *    1  TOOLBENCH  bridge 1.0 · Werkzeug · UART
 *    2  ─────────────────────────────────────────── (the rule)
 *    4  ┌ UART ports ──────────────────────────────────────────────┐
 *    5  │   #  Port  State  TX   RX   RTS  CTS  ...  (a header)     │
 *  6-9  │   1  ACM1  on     17   15   13   19   ...  (one per port)  │
 *   10  └──────────────────────────────────────────────────────────┘
 *   11  ┌ Port 1 ───────────────────────────────────────────────────┐
 *12-17  │  On ...            Speed ...    (twelve fields, two columns)│
 *   18  │  Runs on PIO0, or why it cannot run                         │
 *   19  └──────────────────────────────────────────────────────────┘
 *   22  (messages)
 *   23  > (typed commands)
 *   24  the keys
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "menu.h"

#define D_TITLE  0x01u
#define D_LIST   0x02u
#define D_PORT   0x04u
#define D_MSG    0x10u
#define D_CMD    0x20u
#define D_FOOT   0x40u
#define D_CLEAR  0x80u
#define D_ALL    0xFFu

#define PAGE_ROWS 19

static const char *const field_names[BR_FIELDS] = {
	"On", "TX pin", "RX pin", "RTS pin", "CTS pin", "DTR pin",
	"Speed", "Data bits", "Parity", "Stop bits", "Flow control", "Settings",
};

static const uint32_t speeds[] = {
	300, 600, 1200, 2400, 4800, 9600, 14400, 19200, 38400, 57600, 115200, 230400,
	250000, 460800, 500000, 921600, 1000000, 1500000, 2000000, 3000000,
};
#define NSPEEDS (int)(sizeof speeds / sizeof speeds[0])

static const char help_full[] =
	"The ports (Up and Down choose one):\r\n"
	"  Enter, Right   its settings          Space    on or off\r\n"
	"  1 to 4         choose that port\r\n"
	"Its settings (Esc goes back to the ports):\r\n"
	"  Up, Down       choose a setting      Left, Right  change it\r\n"
	"  0 to 9, Enter  type a pin or a speed Space        on/off, from computer\r\n"
	"Anywhere:\r\n"
	"  S  keep these settings (they come back at the next start)\r\n"
	"  R  back to the kept settings          D  the board's defaults\r\n"
	"  T  back to Toolbelt                   B  the RP2040's bootloader\r\n"
	"  L  draw again                         ?  this page\r\n"
	"\r\n"
	"Typed commands (start with : on this screen; a script just sends them):\r\n"
	"  port 1 on tx 17 rx 15 rts 13 cts 19 dtr - baud 115200 format 8N1\r\n"
	"         flow rtscts follow on          (any of them, in any order)\r\n"
	"  show, save, load, defaults, toolbelt, bootloader, help\r\n"
	"  ui auto|full|basic|plain, theme midnight|dusk|feather|wing|fawn\r\n"
	"\r\n"
	"Settings: from the computer means a program's baud rate and format\r\n"
	"(115200 8N1, ...) apply when it opens the port; fixed keeps these.\r\n"
	"Pins: the RP2040's hardware UARTs run ports whose pins they have;\r\n"
	"other pins get a UART made in PIO (up to four ports in all).\r\n";

static const char help_plain[] =
	"  show                     the ports and their settings\r\n"
	"  port N on|off            port 1 to 4 on or off\r\n"
	"  port N tx P rx P         its pins (P: a GPIO, or - for none);\r\n"
	"         rts P cts P dtr P\r\n"
	"  port N baud B format F   speed and format (8N1, 7E1, ...)\r\n"
	"  port N flow none|rtscts  hardware flow control\r\n"
	"  port N follow on|off     the computer's baud and format apply\r\n"
	"  save, load, defaults     keep the settings; back to them; the board's\r\n"
	"  toolbelt, bootloader     leave the bridge\r\n"
	"  ui full                  the full screen (ui basic: 16 colours)\r\n";

/* ---- output ---- */

static void raw(struct br_menu *m, const char *s) { if (m->out) m->out(m->ctx, s); }

static void say(struct br_menu *m, const char *s) {
	if (!m->t.ui) { raw(m, s); return; }
	size_t n = strlen(m->msg);
	for (; *s && n < sizeof m->msg - 1; s++) {
		if (*s == '\r' || *s == '\n') continue;
		m->msg[n++] = *s;
	}
	m->msg[n] = 0;
	m->dirty |= D_MSG;
}

static void refresh(struct br_menu *m);

static void replan(struct br_menu *m) {
	br_plan(m->cfg, m->board, m->plan);
	m->dirty |= D_LIST | D_PORT;
}

static const char *engine_name(const struct br_plan *q) {
	switch (q->engine) {
	case BR_ENG_UART0: return "UART0";
	case BR_ENG_UART1: return "UART1";
	case BR_ENG_PIO: return q->pio ? "PIO1" : "PIO0";
	}
	return "-";
}

static void bytes(char *s, size_t n, uint32_t v) {
	if (v < 10000) snprintf(s, n, "%lu", (unsigned long)v);
	else if (v < 10000000) snprintf(s, n, "%luK", (unsigned long)(v / 1024));
	else snprintf(s, n, "%luM", (unsigned long)(v / (1024 * 1024)));
}

static void pin_short(int g, char *s, size_t n) {
	if (g == BR_NONE) snprintf(s, n, "-");
	else snprintf(s, n, "%d", g);
}

static void port_row(struct br_menu *m, int i, char *s, size_t n) {
	const struct br_port *p = &m->cfg->port[i];
	const struct br_plan *q = &m->plan[i];
	char tx[4], rx[4], rts[4], cts[4], dtr[4], fmt[8], in[12], out[12];
	pin_short(p->tx, tx, sizeof tx); pin_short(p->rx, rx, sizeof rx);
	pin_short(p->rts, rts, sizeof rts); pin_short(p->cts, cts, sizeof cts);
	pin_short(p->dtr, dtr, sizeof dtr);
	br_format(p, fmt, sizeof fmt);
	struct br_stats st = m->stats ? m->stats[i] : (struct br_stats){ 0, 0, 0 };
	bytes(in, sizeof in, st.in);
	bytes(out, sizeof out, st.out);
	const char *state = !p->on ? "off" : q->engine == BR_ENG_OFF ? "error" : "on";
	snprintf(s, n, "%2d  ACM%d  %-5s %-3s %-3s %-3s %-3s %-3s %7lu  %s  %-6s %-5s %s/%s",
	         i + 1, i + 1, state, tx, rx, rts, cts, dtr, (unsigned long)p->baud, fmt,
	         p->flow ? "rtscts" : "none", engine_name(q), in, out);
}

static void field_value(struct br_menu *m, int f, char *s, size_t n) {
	const struct br_port *p = &m->cfg->port[m->port];
	switch (f) {
	case 0: snprintf(s, n, p->on ? "yes" : "no"); break;
	case 1: br_pin_name(m->board, p->tx, s, n); break;
	case 2: br_pin_name(m->board, p->rx, s, n); break;
	case 3: br_pin_name(m->board, p->rts, s, n); break;
	case 4: br_pin_name(m->board, p->cts, s, n); break;
	case 5: br_pin_name(m->board, p->dtr, s, n); break;
	case 6: snprintf(s, n, "%lu", (unsigned long)p->baud); break;
	case 7: snprintf(s, n, "%u", p->bits); break;
	case 8: snprintf(s, n, "%s", p->parity == BR_PAR_ODD ? "odd" : p->parity == BR_PAR_EVEN ? "even" : "none"); break;
	case 9: snprintf(s, n, "%u", p->stop); break;
	case 10: snprintf(s, n, "%s", p->flow ? "RTS/CTS" : "none"); break;
	case 11: snprintf(s, n, "%s", p->follow ? "from the computer" : "fixed here"); break;
	}
}

static void draw_list(struct br_menu *m) {
	struct tbui *t = &m->t;
	char s[160];
	tbui_box_top(t, 4, "UART ports");
	tbui_box_text(t, 5, TBUI_DIM, "#  Port  State TX  RX  RTS CTS DTR   Speed  Fmt  Flow   UART  In/Out");
	for (int i = 0; i < BR_PORTS; i++) {
		int sel = i == m->port;
		const struct br_port *p = &m->cfg->port[i];
		int role = sel ? (m->focus ? TBUI_SELDIM : TBUI_SEL) : p->on && m->plan[i].engine == BR_ENG_OFF ? TBUI_ERR :
		           p->on ? TBUI_BODY : TBUI_DIM;
		port_row(m, i, s, sizeof s);
		tbui_box_left(t, 6 + i);
		tbui_sgr(t, role);
		tbui_field(t, s, TBUI_INNER);
		tbui_box_right(t);
	}
	tbui_box_bottom(t, 10, NULL);
}

static void draw_port(struct br_menu *m) {
	struct tbui t0, *t = &m->t;
	(void)t0;
	char title[48], v[40], cell[48];
	const struct br_port *p = &m->cfg->port[m->port];
	const struct br_plan *q = &m->plan[m->port];
	snprintf(title, sizeof title, "Port %d (ACM%d)", m->port + 1, m->port + 1);
	tbui_box_top(t, 11, title);
	for (int r = 0; r < 6; r++) {
		tbui_box_left(t, 12 + r);
		for (int col = 0; col < 2; col++) {
			int f = col * 6 + r;
			int sel = m->focus && f == m->field;
			field_value(m, f, v, sizeof v);
			if (sel && m->nnum) snprintf(v, sizeof v, "%s_", m->num);
			tbui_sgr(t, TBUI_BODY);
			tbui_put(t, " ");
			tbui_sgr(t, TBUI_DIM);
			tbui_field(t, field_names[f], 13);
			snprintf(cell, sizeof cell, " %s", v);
			tbui_sgr(t, sel ? TBUI_SEL : TBUI_BODY);
			tbui_field(t, cell, 22);
			tbui_sgr(t, TBUI_BODY);
			tbui_put(t, " ");
		}
		tbui_spaces(t, TBUI_INNER - 2 * 37);
		tbui_box_right(t);
	}
	if (p->on && q->engine == BR_ENG_OFF) {
		snprintf(cell, sizeof cell, "Cannot run: %s", q->why ? q->why : "?");
		tbui_box_text(t, 18, TBUI_ERR, cell);
	} else if (!p->on) {
		tbui_box_text(t, 18, TBUI_DIM, "Off. Space turns it on.");
	} else {
		char s[96];
		snprintf(s, sizeof s, "Runs on %s%s%s.", engine_name(q),
		         q->engine == BR_ENG_PIO ? " (a UART made in PIO, on any pins)" : " (a hardware UART, on its own pins)",
		         p->flow && !q->hw_flow ? "; flow control in software" : "");
		tbui_box_text(t, 18, TBUI_DIM, s);
	}
	tbui_box_bottom(t, 19, NULL);
	tbui_at(t, 20, 1);
	tbui_sgr(t, TBUI_BODY);
	tbui_spaces(t, TBUI_COLS);
	tbui_at(t, 21, 1);
	tbui_spaces(t, TBUI_COLS);
}

static const char *const keys_ports[] = {
	"Up/Dn", "port", "Enter", "settings", "Space", "on/off", "S", "save", "R", "revert",
	"T", "Toolbelt", "?", "help", 0, 0
};
static const char *const keys_port[] = {
	"Up/Dn", "setting", "Lt/Rt", "change", "0-9", "type", "Esc", "ports", "S", "save", "?", "help", 0, 0
};
static const char *const keys_page[] = { "Up/Dn", "scroll", "any other key", "back", 0, 0 };

static void draw_page(struct br_menu *m) {
	struct tbui *t = &m->t;
	char line[TBUI_INNER + 1];
	const char *s = m->page;
	int total = 0;
	for (const char *p = s; *p; p++) if (*p == '\n') total++;
	for (int skip = m->page_top; skip > 0 && *s; s++) if (*s == '\n') skip--;
	tbui_box_top(t, 3, m->page_title);
	for (int r = 0; r < PAGE_ROWS; r++) {
		int n = 0;
		while (*s && *s != '\n') {
			if (*s != '\r' && n < TBUI_INNER - 2) line[n++] = *s;
			s++;
		}
		if (*s == '\n') s++;
		line[n] = 0;
		tbui_box_text(t, 4 + r, TBUI_BODY, line);
	}
	char more[24] = "";
	if (m->page_top + PAGE_ROWS < total) snprintf(more, sizeof more, "%d more below", total - m->page_top - PAGE_ROWS);
	tbui_box_bottom(t, 23, more[0] ? more : NULL);
}

static void refresh(struct br_menu *m) {
	struct tbui *t = &m->t;
	if (!t->ui || !m->dirty || t->probe == 1) return;
	unsigned d = m->dirty;
	m->dirty = 0;
	tbui_begin(t, d & D_CLEAR);
	if (d & D_TITLE) tbui_title(t, "TOOLBENCH", m->title);
	if (m->page) {
		if (d & (D_LIST | D_PORT | D_MSG | D_CMD | D_CLEAR)) draw_page(m);
		if (d & (D_FOOT | D_CLEAR)) tbui_footer(t, keys_page);
		tbui_end(t, 0, 0, 0);
		return;
	}
	if (d & D_LIST) draw_list(m);
	if (d & D_PORT) draw_port(m);
	if (d & D_MSG) tbui_message(t, 22, m->msg, m->msg_err);
	if (d & D_CMD) tbui_command(t, 23, m->line, m->nline);
	if (d & (D_FOOT | D_PORT)) tbui_footer(t, m->focus ? keys_port : keys_ports);
	int n = m->nline > TBUI_COLS - 6 ? TBUI_COLS - 6 : m->nline;
	tbui_end(t, 23, 6 + n, 1);
}

/* ---- plain ---- */

static void show_plain(struct br_menu *m) {
	char s[200], tx[24], rx[24], rts[24], cts[24], fmt[8];
	snprintf(s, sizeof s, "\r\nToolbench bridge %s on %s\r\n", m->version, m->board->name);
	raw(m, s);
	for (int i = 0; i < BR_PORTS; i++) {
		const struct br_port *p = &m->cfg->port[i];
		const struct br_plan *q = &m->plan[i];
		br_pin_name(m->board, p->tx, tx, sizeof tx);
		br_pin_name(m->board, p->rx, rx, sizeof rx);
		br_pin_name(m->board, p->rts, rts, sizeof rts);
		br_pin_name(m->board, p->cts, cts, sizeof cts);
		br_format(p, fmt, sizeof fmt);
		snprintf(s, sizeof s, "port %d (ACM%d) %s: tx %s, rx %s, rts %s, cts %s, %lu %s, flow %s, %s\r\n",
		         i + 1, i + 1, !p->on ? "off" : q->engine == BR_ENG_OFF ? "error" : "on", tx, rx, rts, cts,
		         (unsigned long)p->baud, fmt, p->flow ? "rtscts" : "none",
		         p->follow ? "from the computer" : "fixed");
		raw(m, s);
		if (p->on && q->engine == BR_ENG_OFF) {
			snprintf(s, sizeof s, "  cannot run: %s\r\n", q->why ? q->why : "?");
			raw(m, s);
		} else if (p->on) {
			snprintf(s, sizeof s, "  on %s\r\n", engine_name(q));
			raw(m, s);
		}
	}
}

/* ---- the look ---- */

static void draw(struct br_menu *m) {
	if (m->t.probe == 1) return;
	if (m->t.ui) { m->dirty = D_ALL; refresh(m); return; }
	show_plain(m);
	raw(m, "> ");
}

static void set_want(struct br_menu *m, int want) {
	if (m->t.ui && want != TBUI_FULL && want != TBUI_BASIC) tbui_leave(&m->t);
	m->want = want;
	m->t.ui = want == TBUI_AUTO ? TBUI_PLAIN : want;
	m->t.utf8 = 1;
	m->t.probe = 0;
	if (want == TBUI_AUTO) tbui_probe(&m->t);
}

void br_menu_init(struct br_menu *m, struct br_cfg *cfg, const struct br_board *board,
                  const struct br_stats *stats, const char *version, int toolbelt,
                  void (*out)(void *ctx, const char *s), void *ctx) {
	memset(m, 0, sizeof *m);
	tbui_init(&m->t, out, ctx);
	m->out = out;
	m->ctx = ctx;
	m->cfg = cfg;
	m->board = board;
	m->stats = stats;
	m->version = version;
	m->toolbelt = toolbelt;
	m->want = cfg->ui <= TBUI_AUTO ? cfg->ui : TBUI_AUTO;
	m->t.theme = cfg->theme < TBUI_NTHEMES ? cfg->theme : 0;
	snprintf(m->title, sizeof m->title, "bridge %s\t%s\tUART", version, board->name);
	replan(m);
}

void br_menu_terminal(struct br_menu *m) {
	m->page = NULL;
	if (m->want == TBUI_AUTO) { set_want(m, TBUI_AUTO); return; }
	set_want(m, m->want);
	draw(m);
}

void br_menu_changed(struct br_menu *m) {
	replan(m);
	refresh(m);
}

void br_menu_message(struct br_menu *m, const char *text, int err) {
	if (!m->t.ui) { raw(m, text); raw(m, "\r\n"); return; }
	m->msg[0] = 0;
	say(m, text);
	m->msg_err = err;
	refresh(m);
}

void br_menu_leave(struct br_menu *m) {
	if (m->t.ui) tbui_leave(&m->t);
}

static void page(struct br_menu *m, const char *title, const char *text) {
	if (!m->t.ui) { raw(m, "\r\n"); raw(m, text); return; }
	m->page_title = title;
	m->page = text;
	m->page_top = 0;
	m->dirty = D_ALL;
}

/* ---- commands ---- */

static int ieq(const char *a, const char *b) {
	while (*a && *b && tolower((unsigned char)*a) == tolower((unsigned char)*b)) a++, b++;
	return !*a && !*b;
}

static enum br_act command(struct br_menu *m, char *cmd) {
	char err[100];
	while (*cmd == ' ' || *cmd == ':') cmd++;
	char *e = cmd + strlen(cmd);
	while (e > cmd && e[-1] == ' ') *--e = 0;
	char *arg = strchr(cmd, ' ');
	if (arg) { *arg++ = 0; while (*arg == ' ') arg++; } else arg = cmd + strlen(cmd);
	if (!*cmd) return BR_ACT_NONE;
	if (ieq(cmd, "port") || ieq(cmd, "p")) {
		int changed;
		if (br_command_port(m->cfg, m->board, arg, &changed, err, sizeof err) < 0) {
			say(m, err); say(m, "\r\n");
			m->msg_err = 1;
			return BR_ACT_NONE;
		}
		m->changed = changed;
		if (changed >= 0) m->port = changed;
		replan(m);
		const char *why = changed >= 0 ? m->plan[changed].why : NULL;
		if (why && m->cfg->port[changed].on) {
			snprintf(err, sizeof err, "port %d cannot run: %s\r\n", changed + 1, why);
			say(m, err);
			m->msg_err = 1;
		}
		return BR_ACT_APPLY;
	}
	if (ieq(cmd, "show") || ieq(cmd, "list") || ieq(cmd, "l")) {
		if (m->t.ui) m->dirty = D_ALL; else show_plain(m);
		return BR_ACT_NONE;
	}
	if (ieq(cmd, "save") || ieq(cmd, "s")) return BR_ACT_SAVE;
	if (ieq(cmd, "load") || ieq(cmd, "revert") || ieq(cmd, "r")) return BR_ACT_LOAD;
	if (ieq(cmd, "defaults") || ieq(cmd, "d")) return BR_ACT_DEFAULTS;
	if (ieq(cmd, "bootloader") || ieq(cmd, "b")) return BR_ACT_BOOTLOADER;
	if (ieq(cmd, "toolbelt") || ieq(cmd, "t")) {
		if (!m->toolbelt) { say(m, "Toolbelt is not on this board\r\n"); m->msg_err = 1; return BR_ACT_NONE; }
		return BR_ACT_TOOLBELT;
	}
	if (ieq(cmd, "help") || ieq(cmd, "h") || ieq(cmd, "?")) {
		if (m->t.ui) page(m, "Keys", help_full); else raw(m, help_plain);
		return BR_ACT_NONE;
	}
	if (ieq(cmd, "ui")) {
		int ui = -1;
		for (int i = 0; i < 4; i++) if (ieq(arg, tbui_uis[i])) ui = i;
		if (ui < 0) { say(m, "ui auto, full, basic or plain\r\n"); m->msg_err = 1; return BR_ACT_NONE; }
		m->cfg->ui = (uint8_t)ui;
		m->msg[0] = 0;
		set_want(m, ui);
		if (ui != TBUI_AUTO) draw(m);
		return BR_ACT_NONE;
	}
	if (ieq(cmd, "theme")) {
		for (int i = 0; i < TBUI_NTHEMES; i++)
			if (ieq(arg, tbui_themes[i])) {
				m->cfg->theme = (uint8_t)i;
				m->t.theme = i;
				m->dirty = D_ALL;
				return BR_ACT_NONE;
			}
		say(m, "theme midnight, dusk, feather, wing or fawn\r\n");
		m->msg_err = 1;
		return BR_ACT_NONE;
	}
	say(m, "unknown command (help: the commands)\r\n");
	m->msg_err = 1;
	return BR_ACT_NONE;
}

/* ---- the full screen's keys ---- */

static int pin_step(const struct br_board *b, int g, int dir) {
	for (int k = 0; k < 31; k++) {
		g += dir;
		if (g > 29) g = BR_NONE;
		else if (g < BR_NONE) g = 29;
		if (g == BR_NONE || !(b->reserved >> g & 1)) return g;
	}
	return BR_NONE;
}

/* the chosen field: one step (dir -1, 1), or toggled (dir 0) */
static void change(struct br_menu *m, int dir) {
	struct br_port *p = &m->cfg->port[m->port];
	int8_t *pin[] = { NULL, &p->tx, &p->rx, &p->rts, &p->cts, &p->dtr };
	int f = m->field;
	if (!dir && f != 0 && f != 11 && f != 10 && f != 8) dir = 1;
	if (!dir) dir = 1;
	switch (f) {
	case 0: p->on = !p->on; break;
	case 1: case 2: case 3: case 4: case 5:
		*pin[f] = (int8_t)pin_step(m->board, *pin[f], dir);
		break;
	case 6: {
		int i;
		if (dir > 0) { for (i = 0; i < NSPEEDS && speeds[i] <= p->baud; i++) ; if (i == NSPEEDS) i = NSPEEDS - 1; }
		else { for (i = NSPEEDS - 1; i >= 0 && speeds[i] >= p->baud; i--) ; if (i < 0) i = 0; }
		p->baud = speeds[i];
		break;
	}
	case 7: p->bits = (uint8_t)(p->bits + dir > 8 ? 5 : p->bits + dir < 5 ? 8 : p->bits + dir); break;
	case 8: p->parity = (uint8_t)((p->parity + 3 + dir) % 3); break;
	case 9: p->stop = p->stop == 1 ? 2 : 1; break;
	case 10: p->flow = !p->flow; break;
	case 11: p->follow = !p->follow; break;
	}
	m->changed = m->port;
	replan(m);
}

/* a typed number into the chosen field */
static int set_number(struct br_menu *m) {
	struct br_port *p = &m->cfg->port[m->port];
	long v = atol(m->num);
	int f = m->field;
	char err[64];
	m->nnum = 0;
	m->num[0] = 0;
	m->dirty |= D_PORT;
	if (f >= 1 && f <= 5) {
		if (v > 29) { snprintf(err, sizeof err, "GPIO%ld: 0 to 29", v); say(m, err); m->msg_err = 1; return 0; }
		int8_t *pin[] = { NULL, &p->tx, &p->rx, &p->rts, &p->cts, &p->dtr };
		*pin[f] = (int8_t)v;
	} else if (f == 6) {
		if (v < BR_BAUD_MIN || v > BR_BAUD_MAX) {
			snprintf(err, sizeof err, "speed: %d to %d", BR_BAUD_MIN, BR_BAUD_MAX);
			say(m, err); m->msg_err = 1; return 0;
		}
		p->baud = (uint32_t)v;
	} else if (f == 7) {
		if (v < 5 || v > 8) { say(m, "data bits: 5 to 8"); m->msg_err = 1; return 0; }
		p->bits = (uint8_t)v;
	} else if (f == 9) {
		if (v < 1 || v > 2) { say(m, "stop bits: 1 or 2"); m->msg_err = 1; return 0; }
		p->stop = (uint8_t)v;
	} else {
		return 0;
	}
	m->changed = m->port;
	replan(m);
	return 1;
}

static int is_hotkey(int c) { return c < 128 && c && strchr("sSrRdDtTbBhHlL?", c); }

static enum br_act run(struct br_menu *m, char *cmd) {
	enum br_act a = command(m, cmd);
	if (a == BR_ACT_NONE && m->msg[0] && m->t.ui) m->msg_err = 1;
	return a;
}

static enum br_act hotkey(struct br_menu *m, int c) {
	char cmd[4] = { (char)tolower(c), 0 };
	if (cmd[0] == 'l') { m->dirty = D_ALL; return BR_ACT_NONE; }
	return run(m, cmd);
}

static enum br_act run_line(struct br_menu *m) {
	char cmd[sizeof m->line];
	m->line[m->nline] = 0;
	strcpy(cmd, m->line);
	m->nline = 0;
	m->line[0] = 0;
	m->dirty |= D_CMD;
	return run(m, cmd);
}

static enum br_act press(struct br_menu *m, int k) {
	enum br_act a = BR_ACT_NONE;
	int enter = k == '\r' || k == '\n';
	if (k == '\n' && m->prev == '\r') { m->prev = k; return BR_ACT_NONE; }
	m->prev = k;
	if (m->msg[0]) { m->msg[0] = 0; m->dirty |= D_MSG; }
	m->msg_err = 0;

	if (m->page) {
		int total = 0;
		for (const char *p = m->page; *p; p++) if (*p == '\n') total++;
		int last = total > PAGE_ROWS ? total - PAGE_ROWS : 0, top = m->page_top;
		if (k == TBUI_KEY_UP) top--;
		else if (k == TBUI_KEY_DOWN) top++;
		else if (k == TBUI_KEY_PGUP) top -= PAGE_ROWS;
		else if (k == TBUI_KEY_PGDN) top += PAGE_ROWS;
		else { m->page = NULL; m->dirty = D_ALL; refresh(m); return BR_ACT_NONE; }
		if (top > last) top = last;
		if (top < 0) top = 0;
		if (top != m->page_top) { m->page_top = top; m->dirty |= D_LIST; }
		refresh(m);
		return BR_ACT_NONE;
	}

	if (m->pending) {
		int p = m->pending;
		m->pending = 0;
		if (enter || k == 8 || k == 127 || (k >= 32 && k < 127)) {
			m->line[m->nline++] = (char)p;
			m->line[m->nline] = 0;
			m->dirty |= D_CMD;
		} else if ((a = hotkey(m, p)) != BR_ACT_NONE) {
			refresh(m);
			return a;
		}
	}

	int typing = m->nline > 0;
	if (!typing && m->focus) {
		/* a port's settings */
		switch (k) {
		case TBUI_KEY_UP: m->nnum = 0; m->field = (m->field + BR_FIELDS - 1) % BR_FIELDS; m->dirty |= D_PORT; goto done;
		case TBUI_KEY_DOWN: m->nnum = 0; m->field = (m->field + 1) % BR_FIELDS; m->dirty |= D_PORT; goto done;
		case TBUI_KEY_LEFT: case '-': m->nnum = 0; change(m, -1); a = BR_ACT_APPLY; goto done;
		case TBUI_KEY_RIGHT: case '+': m->nnum = 0; change(m, 1); a = BR_ACT_APPLY; goto done;
		case ' ': m->nnum = 0; change(m, 0); a = BR_ACT_APPLY; goto done;
		case TBUI_KEY_ESC: case '\t':
			if (m->nnum) { m->nnum = 0; m->num[0] = 0; }
			else m->focus = 0;
			m->dirty |= D_LIST | D_PORT;
			goto done;
		case 8: case 127:
			if (m->nnum) { m->num[--m->nnum] = 0; m->dirty |= D_PORT; goto done; }
			break;
		}
		if (enter && m->nnum) { if (set_number(m)) a = BR_ACT_APPLY; goto done; }
		if (enter) { m->nnum = 0; change(m, 0); a = BR_ACT_APPLY; goto done; }
		if (k >= '0' && k <= '9' && m->nnum < 8) {
			m->num[m->nnum++] = (char)k;
			m->num[m->nnum] = 0;
			m->dirty |= D_PORT;
			goto done;
		}
	} else if (!typing) {
		/* the ports */
		switch (k) {
		case TBUI_KEY_UP: m->port = (m->port + BR_PORTS - 1) % BR_PORTS; m->dirty |= D_LIST | D_PORT; goto done;
		case TBUI_KEY_DOWN: m->port = (m->port + 1) % BR_PORTS; m->dirty |= D_LIST | D_PORT; goto done;
		case TBUI_KEY_HOME: m->port = 0; m->dirty |= D_LIST | D_PORT; goto done;
		case TBUI_KEY_END: m->port = BR_PORTS - 1; m->dirty |= D_LIST | D_PORT; goto done;
		case TBUI_KEY_RIGHT: case '\t':
			m->focus = 1; m->dirty |= D_LIST | D_PORT; goto done;
		case ' ':
			m->field = 0; change(m, 0); a = BR_ACT_APPLY; goto done;
		}
		if (enter) { m->focus = 1; m->dirty |= D_LIST | D_PORT; goto done; }
		if (k >= '1' && k < '1' + BR_PORTS) { m->port = k - '1'; m->dirty |= D_LIST | D_PORT; goto done; }
	}

	/* the command line */
	switch (k) {
	case TBUI_KEY_ESC: if (m->nline) { m->nline = 0; m->line[0] = 0; m->dirty |= D_CMD; } break;
	case 12: m->dirty = D_ALL; break;
	case 8: case 127:
		if (m->nline) { m->line[--m->nline] = 0; m->dirty |= D_CMD; }
		break;
	default:
		if (enter) { if (m->nline) a = run_line(m); break; }
		if (k < 32 || k >= 127) break;
		if (!m->nline && is_hotkey(k)) { m->pending = k; m->pending_ms = m->t.now; break; }
		if (m->nline >= (int)sizeof m->line - 1) break;
		m->line[m->nline++] = (char)k;
		m->line[m->nline] = 0;
		m->dirty |= D_CMD;
		break;
	}
done:
	refresh(m);
	return a;
}

/* ---- plain: lines ---- */

static enum br_act plain_key(struct br_menu *m, char c) {
	if (c == '\r' || c == '\n') {
		if (c == '\n' && m->prev == '\r') { m->prev = c; return BR_ACT_NONE; }
		m->prev = c;
		raw(m, "\r\n");
		enum br_act a = run_line(m);
		if (m->msg[0]) { m->msg[0] = 0; }
		/* the prompt, unless the line switched to a full screen (ui full) */
		if (a == BR_ACT_NONE && !m->t.ui) raw(m, "> ");
		return a;
	}
	m->prev = c;
	if (c == 8 || c == 127) {
		if (m->nline) { m->line[--m->nline] = 0; raw(m, "\b \b"); }
		return BR_ACT_NONE;
	}
	if (c >= 32 && c < 127 && m->nline < (int)sizeof m->line - 1) {
		char s[2] = { c, 0 };
		m->line[m->nline++] = c;
		m->line[m->nline] = 0;
		raw(m, s);
	}
	return BR_ACT_NONE;
}

static void events(struct br_menu *m) {
	switch (tbui_event(&m->t)) {
	case TBUI_EV_DECIDED: draw(m); break;
	case TBUI_EV_SILENT:
		raw(m, "\r\n(the terminal did not answer: plain text; `ui full` or `ui basic` for the screen)\r\n");
		draw(m);
		break;
	}
}

static enum br_act key(struct br_menu *m, int k) {
	if (m->t.ui) return press(m, k);
	return k < 256 ? plain_key(m, (char)k) : BR_ACT_NONE;
}

enum br_act br_menu_key(struct br_menu *m, char c) {
	if (!m->t.ui && m->want != TBUI_AUTO) return plain_key(m, c);
	int keys[2];
	enum br_act a = BR_ACT_NONE;
	int n = tbui_byte(&m->t, (unsigned char)c, keys);
	events(m);
	for (int i = 0; i < n; i++) {
		if (keys[i] == TBUI_KEY_ESC && !m->t.ui) continue;
		enum br_act r = key(m, keys[i]);
		if (r != BR_ACT_NONE) a = r;
	}
	return a;
}

enum br_act br_menu_tick(struct br_menu *m, uint32_t ms) {
	int k;
	enum br_act a = BR_ACT_NONE;
	int esc = tbui_tick(&m->t, ms, &k);
	events(m);
	if (m->t.ui) {
		if (esc) a = press(m, k);
		if (m->pending && m->t.now - m->pending_ms >= BR_MENU_BURST_MS) {
			int c = m->pending;
			m->pending = 0;
			enum br_act r = hotkey(m, c);
			if (r != BR_ACT_NONE) a = r;
		}
		/* the byte counts, twice a second when they change */
		if (m->stats && m->t.now - m->stats_ms >= 500) {
			m->stats_ms = m->t.now;
			if (memcmp(m->shown, m->stats, sizeof m->shown)) {
				memcpy(m->shown, m->stats, sizeof m->shown);
				if (!m->page) m->dirty |= D_LIST;
			}
		}
		refresh(m);
	}
	return a;
}
