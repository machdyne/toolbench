/*
 * Toolbench: a tool's settings console (tbn_form.h).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <strings.h>
#include "tbn_form.h"

#define D_TITLE  0x01u
#define D_FORM   0x02u
#define D_STATUS 0x04u
#define D_MSG    0x10u
#define D_CMD    0x20u
#define D_FOOT   0x40u
#define D_CLEAR  0x80u
#define D_ALL    0xFFu

#define PAGE_ROWS 19
#define FORM_TOP 4
#define FORM_ROWS(f) ((f)->tool->form_rows > 0 && (f)->tool->form_rows < TBN_FORM_ROWS ? (f)->tool->form_rows : TBN_FORM_ROWS)
#define STATUS_TOP(f) (FORM_TOP + FORM_ROWS(f) + 2)
#define STATUS_ROWS(f) (20 - STATUS_TOP(f) - 1)

/* a line in a box: UTF-8 as is on a full screen that takes it, else ?; w
 * columns (a character is a column) */
static void text_field(struct tbui *t, const char *s, int w) {
	int n = 0, utf8 = t->ui == TBUI_FULL && t->utf8;
	while (s && *s && n < w) {
		unsigned char c = (unsigned char)*s;
		if (c >= 32 && c < 127) { tbui_putn(t, s, 1); s++; n++; continue; }
		int k = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
		int whole = 1;
		for (int i = 1; i < k; i++) if (((unsigned char)s[i] & 0xC0) != 0x80) whole = 0;
		if (utf8 && k > 1 && whole) tbui_putn(t, s, k);
		else tbui_putn(t, "?", 1);
		s += whole ? k : 1;
		n++;
	}
	tbui_spaces(t, w - n);
}

static void box_text(struct tbui *t, int row, int role, const char *s) {
	tbui_box_left(t, row);
	tbui_sgr(t, role);
	tbui_put(t, " ");
	text_field(t, s, TBUI_INNER - 1);
	tbui_box_right(t);
}

static const char help_keys[] =
	"Up, Down       choose a setting        Left, Right (+, -)  change it\r\n"
	"Space          the next value          0 to 9, Enter       type a number\r\n"
	"S  keep these settings (they come back at the next start)\r\n"
	"R  back to the kept settings           D  the board's defaults\r\n"
	"T  back to Toolbelt                    B  the RP2040's bootloader\r\n"
	"L  draw again                          ?  this page\r\n"
	"\r\n"
	"Typed commands (start with : on this screen; a script just sends them):\r\n"
	"  SETTING VALUE   any setting by its name, as below\r\n"
	"  show, save, load, defaults, toolbelt, bootloader, help\r\n"
	"  ui auto|full|basic|plain, theme midnight|dusk|feather|wing|fawn\r\n";

static const char *const keys_form[] = {
	"Up/Dn", "setting", "Lt/Rt", "change", "S", "save", "R", "revert", "D", "defaults",
	"T", "Toolbelt", "?", "help", 0, 0
};
static const char *const keys_page[] = { "Up/Dn", "scroll", "any other key", "back", 0, 0 };

/* ---- output ---- */

static void raw(struct tbn_form *f, const char *s) { tbui_raw(&f->t, s); }

/* a message: on the message line (full screen), or a line of text */
static void say(struct tbn_form *f, const char *s) {
	if (!f->t.ui) { raw(f, s); return; }
	size_t n = strlen(f->msg);
	snprintf(f->msg + n, sizeof f->msg - n, "%s", s);
	n = strlen(f->msg);
	while (n && (f->msg[n - 1] == '\r' || f->msg[n - 1] == '\n')) f->msg[--n] = 0;
	f->dirty |= D_MSG;
}

static void error(struct tbn_form *f, const char *s) {
	say(f, s);
	if (!f->t.ui) raw(f, "\r\n");
	f->msg_err = 1;
}

static int ieq(const char *a, const char *b) {
	while (*a && *b && tolower((unsigned char)*a) == tolower((unsigned char)*b)) a++, b++;
	return !*a && !*b;
}

/* ---- values ---- */

void tbn_pin_name(const struct tbn_tool *tool, int g, char *s, int n) {
	if (g < 0) { snprintf(s, (size_t)n, "none"); return; }
	const char *l = tool->labels && g < 30 ? tool->labels[g] : NULL;
	if (l) snprintf(s, (size_t)n, "GPIO%d (%s)", g, l);
	else snprintf(s, (size_t)n, "GPIO%d", g);
}

static int nchoices(const struct tbn_field *d) {
	int n = 0;
	while (d->choices[n]) n++;
	return n;
}

static void value(struct tbn_form *f, const struct tbn_field *d, char *s, int n) {
	int v = *d->val;
	switch (d->kind) {
	case TBN_CHOICE:
		if (v < 0 || v >= nchoices(d)) { snprintf(s, (size_t)n, "?"); break; }
		snprintf(s, (size_t)n, "%s", d->shown ? d->shown[v] : d->choices[v]);
		break;
	case TBN_PIN:
		tbn_pin_name(f->tool, v, s, n);
		break;
	default:
		snprintf(s, (size_t)n, "%d%s%s", v, d->unit ? " " : "", d->unit ? d->unit : "");
		break;
	}
}

/* the value as a command would say it */
static void word(const struct tbn_field *d, char *s, int n) {
	int v = *d->val;
	if (d->kind == TBN_CHOICE && v >= 0 && v < nchoices(d)) snprintf(s, (size_t)n, "%s", d->choices[v]);
	else if (d->kind == TBN_PIN) { if (v < 0) snprintf(s, (size_t)n, "none"); else snprintf(s, (size_t)n, "gpio%d", v); }
	else snprintf(s, (size_t)n, "%d", v);
}

static const char *check(struct tbn_form *f, char *buf, int n) {
	return f->tool->check ? f->tool->check(f->app, buf, n) : NULL;
}

static int pin_ok(struct tbn_form *f, const struct tbn_field *d, int g) {
	if (g < 0) return d->min < 0;
	return g <= 29 && g >= (d->min > 0 ? d->min : 0) && g <= d->max && !(f->tool->reserved >> g & 1);
}

/* set a field to v if that is a value it can take and the tool's check
 * agrees; else leave it, and say why (if loud) */
static int try_set(struct tbn_form *f, const struct tbn_field *d, int v, int loud) {
	char buf[100], s[120];
	const char *why = NULL;
	if (d->kind == TBN_PIN && !pin_ok(f, d, v)) {
		if (v >= 0 && v <= 29 && (f->tool->reserved >> v & 1)) snprintf(buf, sizeof buf, "GPIO%d is the board's own", v);
		else snprintf(buf, sizeof buf, "%s: GPIO%d to %d%s", d->label, d->min > 0 ? d->min : 0, d->max > 29 ? 29 : d->max,
		              d->min < 0 ? ", or none" : "");
		why = buf;
	} else if (d->kind == TBN_CHOICE && (v < 0 || v >= nchoices(d))) {
		why = "no such value";
	} else if (d->kind == TBN_NUMBER && (v < d->min || v > d->max)) {
		snprintf(buf, sizeof buf, "%s: %d to %d", d->label, d->min, d->max);
		why = buf;
	} else {
		int old = *d->val;
		*d->val = v;
		why = check(f, buf, sizeof buf);
		if (why) *d->val = old;
	}
	if (why && loud) { snprintf(s, sizeof s, "%s (not changed)", why); error(f, s); }
	return !why;
}

/* one step (dir -1, 1): the next value that works */
static int step(struct tbn_form *f, const struct tbn_field *d, int dir) {
	int v = *d->val;
	if (d->kind == TBN_CHOICE) {
		int n = nchoices(d);
		for (int k = 1; k < n; k++)
			if (try_set(f, d, ((v + dir * k) % n + n) % n, 0)) return 1;
	} else if (d->kind == TBN_PIN) {
		int lo = d->min < 0 ? -1 : d->min, hi = d->max > 29 ? 29 : d->max, span = hi - lo + 1;
		for (int k = 1; k < span; k++) {
			int g = v + dir * k;
			g = ((g - lo) % span + span) % span + lo;
			if (try_set(f, d, g, 0)) return 1;
		}
	} else if (d->steps) {
		int i, n = 0;
		while (d->steps[n] >= 0) n++;
		if (dir > 0) { for (i = 0; i < n && d->steps[i] <= v; i++) ; }
		else { for (i = n - 1; i >= 0 && d->steps[i] >= v; i--) ; }
		for (; i >= 0 && i < n; i += dir)
			if (try_set(f, d, (int)d->steps[i], 0)) return 1;
	} else {
		for (int x = v + dir; x >= d->min && x <= d->max; x += dir)
			if (try_set(f, d, x, 0)) return 1;
	}
	error(f, "No other value works with the other settings.");
	return 0;
}

/* a value from a command: a choice's name, a number, a pin (gpio12, gp12, 12, none) */
static int parse(struct tbn_form *f, const struct tbn_field *d, const char *a) {
	char s[100];
	if (d->kind == TBN_CHOICE) {
		for (int i = 0; d->choices[i]; i++) if (ieq(a, d->choices[i])) return try_set(f, d, i, 1);
		snprintf(s, sizeof s, "%s:", d->key);
		for (int i = 0; d->choices[i]; i++) { strncat(s, " ", sizeof s - strlen(s) - 1); strncat(s, d->choices[i], sizeof s - strlen(s) - 1); }
		error(f, s);
		return 0;
	}
	if (d->kind == TBN_PIN) {
		if (ieq(a, "none") || ieq(a, "off") || ieq(a, "-")) return try_set(f, d, -1, 1);
		if (!strncasecmp(a, "gpio", 4)) a += 4;
		else if (!strncasecmp(a, "gp", 2)) a += 2;
	}
	char *end;
	long v = strtol(a, &end, 10);
	if (!*a || *end) {
		snprintf(s, sizeof s, "%s: a %s", d->key, d->kind == TBN_PIN ? "GPIO number (or none)" : "number");
		error(f, s);
		return 0;
	}
	return try_set(f, d, (int)v, 1);
}

/* ---- the screen ---- */

static void draw_form(struct tbn_form *f) {
	struct tbui *t = &f->t;
	char v[48], cell[56];
	int rows = FORM_ROWS(f);
	tbui_box_top(t, FORM_TOP, "Settings");
	for (int r = 0; r < rows; r++) {
		tbui_box_left(t, FORM_TOP + 1 + r);
		for (int col = 0; col < 2; col++) {
			int i = col * rows + r;
			int sel = i == f->field;
			tbui_sgr(t, TBUI_BODY);
			tbui_put(t, " ");
			if (i < f->tool->nfields) {
				const struct tbn_field *d = &f->tool->fields[i];
				value(f, d, v, sizeof v);
				if (sel && f->nnum) snprintf(v, sizeof v, "%s_", f->num);
				tbui_sgr(t, TBUI_DIM);
				tbui_field(t, d->label, 13);
				snprintf(cell, sizeof cell, " %s", v);
				tbui_sgr(t, sel ? TBUI_SEL : TBUI_BODY);
				tbui_field(t, cell, 22);
			} else {
				tbui_spaces(t, 35);
			}
			tbui_sgr(t, TBUI_BODY);
			tbui_put(t, " ");
		}
		tbui_spaces(t, TBUI_INNER - 2 * 37);
		tbui_box_right(t);
	}
	tbui_box_bottom(t, FORM_TOP + 1 + rows, NULL);
}

static char status_buf[TBN_STATUS_MAX][TBN_LINE];

static int status_lines(struct tbn_form *f, int max) {
	if (max > TBN_STATUS_MAX) max = TBN_STATUS_MAX;
	for (int i = 0; i < max; i++) status_buf[i][0] = 0;
	if (f->tool->status) f->tool->status(f->app, status_buf, max);
	return max;
}

static void draw_status(struct tbn_form *f) {
	struct tbui *t = &f->t;
	char buf[100];
	int top = STATUS_TOP(f), n = status_lines(f, STATUS_ROWS(f));
	const char *why = check(f, buf, sizeof buf);
	tbui_box_top(t, top, f->tool->status_title ? f->tool->status_title : "Status");
	for (int i = 0; i < n; i++) {
		if (why && i == 0) {
			char s[120];
			snprintf(s, sizeof s, "Cannot run: %s", why);
			box_text(t, top + 1 + i, TBUI_ERR, s);
		} else {
			box_text(t, top + 1 + i, i ? TBUI_BODY : TBUI_HEAD, status_buf[i]);
		}
	}
	tbui_box_bottom(t, top + 1 + n, NULL);
	tbui_at(t, top + 2 + n, 1);
	tbui_sgr(t, TBUI_BODY);
	tbui_spaces(t, TBUI_COLS);
}

static void draw_page(struct tbn_form *f) {
	struct tbui *t = &f->t;
	char line[TBN_LINE];
	const char *s = f->page;
	int total = 0;
	for (const char *p = s; *p; p++) if (*p == '\n') total++;
	for (int skip = f->page_top; skip > 0 && *s; s++) if (*s == '\n') skip--;
	tbui_box_top(t, 3, f->page_title);
	for (int r = 0; r < PAGE_ROWS; r++) {
		int n = 0;
		while (*s && *s != '\n') {
			if (*s != '\r' && n < TBN_LINE - 1) line[n++] = *s;
			s++;
		}
		if (*s == '\n') s++;
		line[n] = 0;
		box_text(t, 4 + r, TBUI_BODY, line);
	}
	char more[24] = "";
	if (f->page_top + PAGE_ROWS < total) snprintf(more, sizeof more, "%d more below", total - f->page_top - PAGE_ROWS);
	tbui_box_bottom(t, 23, more[0] ? more : NULL);
}

static void refresh(struct tbn_form *f) {
	struct tbui *t = &f->t;
	if (!t->ui || !f->dirty || t->probe == 1) return;
	unsigned d = f->dirty;
	f->dirty = 0;
	tbui_begin(t, d & D_CLEAR);
	if (d & D_TITLE) tbui_title(t, "TOOLBENCH", f->title);
	if (f->page) {
		if (d & (D_FORM | D_STATUS | D_MSG | D_CMD | D_CLEAR)) draw_page(f);
		if (d & (D_FOOT | D_CLEAR)) tbui_footer(t, keys_page);
		tbui_end(t, 0, 0, 0);
		return;
	}
	if (d & D_FORM) draw_form(f);
	if (d & (D_STATUS | D_FORM)) draw_status(f);
	if (d & D_MSG) tbui_message(t, 22, f->msg, f->msg_err);
	if (d & D_CMD) tbui_command(t, 23, f->line, f->nline);
	if (d & D_FOOT) tbui_footer(t, keys_form);
	int n = f->nline > TBUI_COLS - 6 ? TBUI_COLS - 6 : f->nline;
	tbui_end(t, 23, 6 + n, 1);
}

/* ---- plain: lines ---- */

/* text as plain text: ASCII, anything else ? (any length) */
static void plain_line(struct tbn_form *f, const char *s) {
	char o[129];
	int n = 0;
	while (*s) {
		unsigned char c = (unsigned char)*s;
		if (c < 128) o[n++] = *s++;
		else {
			int k = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
			o[n++] = '?';
			while (k-- && *s) s++;
		}
		if (n == 128) { o[n] = 0; raw(f, o); n = 0; }
	}
	o[n] = 0;
	raw(f, o);
}

static void show_plain(struct tbn_form *f) {
	char s[200], v[48], w[40], buf[100];
	snprintf(s, sizeof s, "\r\nToolbench %s %s on %s\r\n", f->tool->name, f->tool->version, f->tool->board);
	raw(f, s);
	for (int i = 0; i < f->tool->nfields; i++) {
		const struct tbn_field *d = &f->tool->fields[i];
		value(f, d, v, sizeof v);
		word(d, w, sizeof w);
		snprintf(s, sizeof s, "  %-14s %-24s (%s %s)\r\n", d->label, v, d->key, w);
		raw(f, s);
	}
	const char *why = check(f, buf, sizeof buf);
	if (why) { snprintf(s, sizeof s, "cannot run: %s\r\n", why); raw(f, s); }
	int n = status_lines(f, STATUS_ROWS(f));
	for (int i = 0; i < n; i++)
		if (status_buf[i][0]) { plain_line(f, status_buf[i]); raw(f, "\r\n"); }
}

static void draw(struct tbn_form *f) {
	if (f->t.probe == 1) return;
	if (f->t.ui) { f->dirty = D_ALL; refresh(f); return; }
	show_plain(f);
	raw(f, "> ");
}

static void set_want(struct tbn_form *f, int want) {
	if (f->t.ui && want != TBUI_FULL && want != TBUI_BASIC) tbui_leave(&f->t);
	f->want = want;
	f->t.ui = want == TBUI_AUTO ? TBUI_PLAIN : want;
	f->t.utf8 = 1;
	f->t.probe = 0;
	if (want == TBUI_AUTO) tbui_probe(&f->t);
}

static void page(struct tbn_form *f, const char *title, const char *text) {
	if (!f->t.ui) { raw(f, "\r\n"); plain_line(f, text); return; }
	f->page_title = title;
	f->page = text;
	f->page_top = 0;
	f->dirty = D_ALL;
}

static void make_help(struct tbn_form *f) {
	char *o = f->helptext;
	size_t n = 0, max = sizeof f->helptext;
#define ADD(...) do { if (n < max) n += (size_t)snprintf(o + n, max - n, __VA_ARGS__); } while (0)
	if (f->tool->help) ADD("%s\r\n", f->tool->help);
	ADD("%s\r\nThe settings, as commands:\r\n", help_keys);
	for (int i = 0; i < f->tool->nfields; i++) {
		const struct tbn_field *d = &f->tool->fields[i];
		ADD("  %-12s ", d->key);
		if (d->kind == TBN_CHOICE) {
			for (int k = 0; d->choices[k]; k++) ADD("%s%s", k ? "|" : "", d->choices[k]);
		} else if (d->kind == TBN_PIN) {
			ADD("gpioN%s", d->min < 0 ? "|none" : "");
		} else {
			ADD("%d to %d%s%s", d->min, d->max, d->unit ? " " : "", d->unit ? d->unit : "");
		}
		ADD("\r\n");
	}
#undef ADD
}

void tbn_form_init(struct tbn_form *f, const struct tbn_tool *tool, void *app,
                   uint8_t *ui, uint8_t *theme, int toolbelt,
                   void (*out)(void *ctx, const char *s), void *ctx) {
	memset(f, 0, sizeof *f);
	tbui_init(&f->t, out, ctx);
	f->out = out;
	f->ctx = ctx;
	f->tool = tool;
	f->app = app;
	f->ui = ui;
	f->theme = theme;
	f->toolbelt = toolbelt;
	f->want = *ui <= TBUI_AUTO ? *ui : TBUI_AUTO;
	f->t.theme = *theme < TBUI_NTHEMES ? *theme : 0;
	snprintf(f->title, sizeof f->title, "%s %s\t%s\t%s", tool->name, tool->version, tool->board, tool->what);
	make_help(f);
}

void tbn_form_terminal(struct tbn_form *f) {
	f->page = NULL;
	if (f->want == TBUI_AUTO) { set_want(f, TBUI_AUTO); return; }
	set_want(f, f->want);
	draw(f);
}

void tbn_form_changed(struct tbn_form *f) {
	f->dirty |= D_FORM | D_STATUS;
	refresh(f);
}

void tbn_form_status(struct tbn_form *f) {
	if (f->page) return;
	f->dirty |= D_STATUS;
	refresh(f);
}

void tbn_form_message(struct tbn_form *f, const char *text, int err) {
	if (!f->t.ui) { raw(f, text); raw(f, "\r\n"); return; }
	f->msg[0] = 0;
	say(f, text);
	f->msg_err = err;
	refresh(f);
}

void tbn_form_page(struct tbn_form *f, const char *title, const char *text) {
	page(f, title, text);
	refresh(f);
}

void tbn_form_page_changed(struct tbn_form *f) {
	if (!f->page || !f->t.ui) return;
	f->dirty |= D_FORM | D_TITLE;
	refresh(f);
}

int tbn_form_page_shown(const struct tbn_form *f, const char *text) { return f->page == text && f->t.ui; }

void tbn_form_leave(struct tbn_form *f) {
	if (f->t.ui) tbui_leave(&f->t);
}

/* ---- commands ---- */

static enum tbn_act command(struct tbn_form *f, char *cmd) {
	while (*cmd == ' ' || *cmd == ':') cmd++;
	char *e = cmd + strlen(cmd);
	while (e > cmd && e[-1] == ' ') *--e = 0;
	char *arg = strchr(cmd, ' ');
	if (arg) { *arg++ = 0; while (*arg == ' ') arg++; } else arg = cmd + strlen(cmd);
	if (!*cmd) return TBN_ACT_NONE;
	for (int i = 0; i < f->tool->nfields; i++) {
		const struct tbn_field *d = &f->tool->fields[i];
		if (!ieq(cmd, d->key)) continue;
		if (!*arg) {
			char v[48], s[80];
			value(f, d, v, sizeof v);
			snprintf(s, sizeof s, "%s: %s\r\n", d->label, v);
			say(f, s);
			return TBN_ACT_NONE;
		}
		f->field = i;
		f->dirty |= D_FORM | D_STATUS;
		return parse(f, d, arg) ? TBN_ACT_APPLY : TBN_ACT_NONE;
	}
	if (ieq(cmd, "show") || ieq(cmd, "list") || ieq(cmd, "l")) {
		if (f->t.ui) f->dirty = D_ALL; else show_plain(f);
		return TBN_ACT_NONE;
	}
	if (ieq(cmd, "save") || ieq(cmd, "s")) return TBN_ACT_SAVE;
	if (ieq(cmd, "load") || ieq(cmd, "revert") || ieq(cmd, "r")) return TBN_ACT_LOAD;
	if (ieq(cmd, "defaults") || ieq(cmd, "d")) return TBN_ACT_DEFAULTS;
	if (ieq(cmd, "bootloader") || ieq(cmd, "b")) return TBN_ACT_BOOTLOADER;
	if (ieq(cmd, "toolbelt") || ieq(cmd, "t")) {
		if (!f->toolbelt) { error(f, "Toolbelt is not on this board"); return TBN_ACT_NONE; }
		return TBN_ACT_TOOLBELT;
	}
	if (ieq(cmd, "help") || ieq(cmd, "h") || ieq(cmd, "?")) {
		page(f, "Keys and commands", f->helptext);
		return TBN_ACT_NONE;
	}
	if (ieq(cmd, "ui")) {
		int ui = -1;
		for (int i = 0; i < 4; i++) if (ieq(arg, tbui_uis[i])) ui = i;
		if (ui < 0) { error(f, "ui auto, full, basic or plain"); return TBN_ACT_NONE; }
		*f->ui = (uint8_t)ui;
		f->msg[0] = 0;
		set_want(f, ui);
		if (ui != TBUI_AUTO) draw(f);
		return TBN_ACT_NONE;
	}
	if (ieq(cmd, "theme")) {
		for (int i = 0; i < TBUI_NTHEMES; i++)
			if (ieq(arg, tbui_themes[i])) {
				*f->theme = (uint8_t)i;
				f->t.theme = i;
				f->dirty = D_ALL;
				return TBN_ACT_NONE;
			}
		error(f, "theme midnight, dusk, feather, wing or fawn");
		return TBN_ACT_NONE;
	}
	enum tbn_act act = TBN_ACT_NONE;
	if (f->tool->command && f->tool->command(f->app, f, cmd, arg, &act)) return act;
	error(f, "unknown command (help: the commands)");
	return TBN_ACT_NONE;
}

/* ---- the full screen's keys ---- */

static int is_hotkey(const struct tbn_form *f, int c) {
	if (c >= 128 || !c) return 0;
	if (strchr("sSrRdDtTbBhHlL?", c)) return 1;
	return f->tool->keys && (strchr(f->tool->keys, c) || strchr(f->tool->keys, c | 0x20));
}

static enum tbn_act run(struct tbn_form *f, char *cmd) { return command(f, cmd); }

static enum tbn_act hotkey(struct tbn_form *f, int c) {
	char cmd[4] = { (char)tolower(c), 0 };
	if (cmd[0] == 'l') { f->dirty = D_ALL; return TBN_ACT_NONE; }
	return run(f, cmd);
}

static enum tbn_act run_line(struct tbn_form *f) {
	char cmd[sizeof f->line];
	f->line[f->nline] = 0;
	strcpy(cmd, f->line);
	f->nline = 0;
	f->line[0] = 0;
	f->dirty |= D_CMD;
	return run(f, cmd);
}

static enum tbn_act typed_number(struct tbn_form *f) {
	const struct tbn_field *d = &f->tool->fields[f->field];
	int v = atoi(f->num);
	f->nnum = 0;
	f->num[0] = 0;
	f->dirty |= D_FORM | D_STATUS;
	if (d->kind == TBN_CHOICE) { error(f, "Left and Right change this one"); return TBN_ACT_NONE; }
	return try_set(f, d, v, 1) ? TBN_ACT_APPLY : TBN_ACT_NONE;
}

static enum tbn_act press(struct tbn_form *f, int k) {
	enum tbn_act a = TBN_ACT_NONE;
	int enter = k == '\r' || k == '\n';
	int nf = f->tool->nfields;
	if (k == '\n' && f->prev == '\r') { f->prev = k; return TBN_ACT_NONE; }
	f->prev = k;
	if (f->msg[0]) { f->msg[0] = 0; f->dirty |= D_MSG; }
	f->msg_err = 0;

	if (f->page) {
		int total = 0;
		for (const char *p = f->page; *p; p++) if (*p == '\n') total++;
		int last = total > PAGE_ROWS ? total - PAGE_ROWS : 0, top = f->page_top;
		if (k == TBUI_KEY_UP) top--;
		else if (k == TBUI_KEY_DOWN) top++;
		else if (k == TBUI_KEY_PGUP) top -= PAGE_ROWS;
		else if (k == TBUI_KEY_PGDN) top += PAGE_ROWS;
		else { f->page = NULL; f->dirty = D_ALL; refresh(f); return TBN_ACT_NONE; }
		if (top > last) top = last;
		if (top < 0) top = 0;
		if (top != f->page_top) { f->page_top = top; f->dirty |= D_FORM; }
		refresh(f);
		return TBN_ACT_NONE;
	}

	if (f->pending) {
		int p = f->pending;
		f->pending = 0;
		if (enter || k == 8 || k == 127 || (k >= 32 && k < 127)) {
			f->line[f->nline++] = (char)p;
			f->line[f->nline] = 0;
			f->dirty |= D_CMD;
		} else if ((a = hotkey(f, p)) != TBN_ACT_NONE) {
			refresh(f);
			return a;
		}
	}

	if (!f->nline && nf) {
		const struct tbn_field *d = &f->tool->fields[f->field];
		switch (k) {
		case TBUI_KEY_UP: f->nnum = 0; f->field = (f->field + nf - 1) % nf; f->dirty |= D_FORM; goto done;
		case TBUI_KEY_DOWN: f->nnum = 0; f->field = (f->field + 1) % nf; f->dirty |= D_FORM; goto done;
		case TBUI_KEY_HOME: f->nnum = 0; f->field = 0; f->dirty |= D_FORM; goto done;
		case TBUI_KEY_END: f->nnum = 0; f->field = nf - 1; f->dirty |= D_FORM; goto done;
		case TBUI_KEY_LEFT: case '-': f->nnum = 0; if (step(f, d, -1)) a = TBN_ACT_APPLY; f->dirty |= D_FORM | D_STATUS; goto done;
		case TBUI_KEY_RIGHT: case '+': case ' ': f->nnum = 0; if (step(f, d, 1)) a = TBN_ACT_APPLY; f->dirty |= D_FORM | D_STATUS; goto done;
		case TBUI_KEY_ESC:
			if (f->nnum) { f->nnum = 0; f->num[0] = 0; f->dirty |= D_FORM; goto done; }
			break;
		case 8: case 127:
			if (f->nnum) { f->num[--f->nnum] = 0; f->dirty |= D_FORM; goto done; }
			break;
		}
		if (enter && f->nnum) { a = typed_number(f); goto done; }
		if (k >= '0' && k <= '9' && f->nnum < 8 && d->kind != TBN_CHOICE) {
			f->num[f->nnum++] = (char)k;
			f->num[f->nnum] = 0;
			f->dirty |= D_FORM;
			goto done;
		}
	}

	/* the command line */
	switch (k) {
	case TBUI_KEY_ESC: if (f->nline) { f->nline = 0; f->line[0] = 0; f->dirty |= D_CMD; } break;
	case 12: f->dirty = D_ALL; break;
	case 8: case 127:
		if (f->nline) { f->line[--f->nline] = 0; f->dirty |= D_CMD; }
		break;
	default:
		if (enter) { if (f->nline) a = run_line(f); break; }
		if (k < 32 || k >= 127) break;
		if (!f->nline && is_hotkey(f, k)) { f->pending = k; f->pending_ms = f->t.now; break; }
		if (f->nline >= (int)sizeof f->line - 1) break;
		f->line[f->nline++] = (char)k;
		f->line[f->nline] = 0;
		f->dirty |= D_CMD;
		break;
	}
done:
	refresh(f);
	return a;
}

/* ---- plain ---- */

static enum tbn_act plain_key(struct tbn_form *f, char c) {
	if (c == '\r' || c == '\n') {
		if (c == '\n' && f->prev == '\r') { f->prev = c; return TBN_ACT_NONE; }
		f->prev = c;
		raw(f, "\r\n");
		enum tbn_act a = run_line(f);
		f->msg[0] = 0;
		/* the prompt, unless the line switched to a full screen (ui full) */
		if (a == TBN_ACT_NONE && !f->t.ui) raw(f, "> ");
		return a;
	}
	f->prev = c;
	if (c == 8 || c == 127) {
		if (f->nline) { f->line[--f->nline] = 0; raw(f, "\b \b"); }
		return TBN_ACT_NONE;
	}
	if (c >= 32 && c < 127 && f->nline < (int)sizeof f->line - 1) {
		char s[2] = { c, 0 };
		f->line[f->nline++] = c;
		f->line[f->nline] = 0;
		raw(f, s);
	}
	return TBN_ACT_NONE;
}

static void events(struct tbn_form *f) {
	switch (tbui_event(&f->t)) {
	case TBUI_EV_DECIDED: draw(f); break;
	case TBUI_EV_SILENT:
		raw(f, "\r\n(the terminal did not answer: plain text; `ui full` or `ui basic` for the screen)\r\n");
		draw(f);
		break;
	}
}

enum tbn_act tbn_form_key(struct tbn_form *f, char c) {
	if (!f->t.ui && f->want != TBUI_AUTO) return plain_key(f, c);
	int keys[2];
	enum tbn_act a = TBN_ACT_NONE;
	int n = tbui_byte(&f->t, (unsigned char)c, keys);
	events(f);
	for (int i = 0; i < n; i++) {
		if (keys[i] == TBUI_KEY_ESC && !f->t.ui) continue;
		enum tbn_act r = f->t.ui ? press(f, keys[i]) : keys[i] < 256 ? plain_key(f, (char)keys[i]) : TBN_ACT_NONE;
		if (r != TBN_ACT_NONE) a = r;
	}
	return a;
}

enum tbn_act tbn_form_tick(struct tbn_form *f, uint32_t ms) {
	int k;
	enum tbn_act a = TBN_ACT_NONE;
	int esc = tbui_tick(&f->t, ms, &k);
	events(f);
	if (f->t.ui) {
		if (esc) a = press(f, k);
		if (f->pending && f->t.now - f->pending_ms >= TBN_BURST_MS) {
			int c = f->pending;
			f->pending = 0;
			enum tbn_act r = hotkey(f, c);
			if (r != TBN_ACT_NONE) a = r;
		}
		refresh(f);
	}
	return a;
}
