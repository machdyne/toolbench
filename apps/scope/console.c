/*
 * Toolbench scope: its settings, the trigger, the measurements, the plot,
 * its console's part (scope.h).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "scope.h"

static const uint32_t rates[SCOPE_RATES] = { 500000, 250000, 100000, 50000, 25000, 10000, 5000, 2500, 1000 };
static const char *const rate_c[] = { "500k", "250k", "100k", "50k", "25k", "10k", "5k", "2.5k", "1k", NULL };
static const char *const rate_s[] = { "500 kS/s (2.9 ms)", "250 kS/s (5.8 ms)", "100 kS/s (14 ms)", "50 kS/s (29 ms)",
                                      "25 kS/s (58 ms)", "10 kS/s (144 ms)", "5 kS/s (0.29 s)", "2.5 kS/s (0.58 s)",
                                      "1 kS/s (1.4 s)", NULL };
static const char *const input_c[] = { "adc0", "adc1", "adc2", "adc3", NULL };
static const char *const input_s[] = { "ADC0 (GPIO26)", "ADC1 (GPIO27)", "ADC2 (GPIO28)", "ADC3 (GPIO29)", NULL };
static const char *const trig_c[] = { "auto", "rising", "falling", "none", NULL };
static const char *const range_c[] = { "full", "fit", NULL };
static const char *const range_s[] = { "0 to 3.3 V", "fit the signal", NULL };
static const char *const hold_c[] = { "run", "hold", NULL };
static const int32_t level_steps[] = { 0, 100, 250, 500, 750, 1000, 1250, 1500, 1650, 1750, 2000, 2250, 2500,
                                       2750, 3000, 3200, 3300, -1 };

void scope_cfg_defaults(struct scope_cfg *c) {
	*c = scope_defaults;
	c->magic = SCOPE_MAGIC;
	c->version = SCOPE_VERSION;
	c->size = sizeof *c;
}

int scope_cfg_valid(const struct scope_cfg *c) {
	return c->magic == SCOPE_MAGIC && c->version == SCOPE_VERSION && c->size == sizeof *c &&
	       c->input >= 0 && c->input <= 3 && c->rate >= 0 && c->rate < SCOPE_RATES && c->trig >= 0 &&
	       c->trig <= 3 && c->level >= 0 && c->level <= SCOPE_MV && c->range >= 0 && c->range <= 1 &&
	       c->hold >= 0 && c->hold <= 1;
}

const char *scope_check(const struct scope_cfg *c, char *buf, int n) {
	int g = 26 + (int)c->input;
	if (tbn_board.reserved >> g & 1) {
		snprintf(buf, (size_t)n, "ADC%d (GPIO%d) is the board's own", (int)c->input, g);
		return buf;
	}
	return NULL;
}

uint32_t scope_rate_hz(int i) { return rates[i < 0 ? 0 : i >= SCOPE_RATES ? SCOPE_RATES - 1 : i]; }

int scope_mv(int raw) { return (raw * SCOPE_MV + 2048) / 4096; }

static int raw_of(int mv) { return (mv * 4096 + SCOPE_MV / 2) / SCOPE_MV; }

int scope_trigger(const uint16_t *s, int from, int to, int level, int hyst, int rising) {
	/* armed once the signal is on the far side of the level by the hysteresis */
	int armed = 0;
	for (int i = from; i < to; i++) {
		int v = s[i];
		if (rising) {
			if (v < level - hyst) armed = 1;
			else if (armed && v >= level) return i;
		} else {
			if (v > level + hyst) armed = 1;
			else if (armed && v <= level) return i;
		}
	}
	return -1;
}

void scope_measure(const uint16_t *s, int n, uint32_t rate, struct scope_meas *m) {
	memset(m, 0, sizeof *m);
	if (n <= 0) return;
	int lo = 4095, hi = 0;
	long sum = 0;
	for (int i = 0; i < n; i++) {
		if (s[i] < lo) lo = s[i];
		if (s[i] > hi) hi = s[i];
		sum += s[i];
	}
	m->min_mv = scope_mv(lo);
	m->max_mv = scope_mv(hi);
	m->mean_mv = scope_mv((int)(sum / n));
	/* the frequency: rising crossings of the middle, a tenth of the swing as hysteresis */
	int mid = (lo + hi) / 2, hyst = (hi - lo) / 10;
	if (hi - lo < 40) return;               /* flat (or noise): no frequency */
	int first = -1, last = -1, count = 0, i = 0;
	for (;;) {
		int k = scope_trigger(s, i, n, mid, hyst, 1);
		if (k < 0) break;
		if (first < 0) first = k;
		last = k;
		count++;
		i = k + 1;
	}
	if (count >= 2 && last > first) m->hz = (double)(count - 1) * rate / (last - first);
}

/* ---- the plot ---- */

/* a Braille character's dot for column x (0, 1) and row y (0-3, from the top) */
static int dot(int x, int y) {
	static const uint8_t bits[2][4] = { { 0x01, 0x02, 0x04, 0x40 }, { 0x08, 0x10, 0x20, 0x80 } };
	return bits[x][y];
}

void scope_plot(const uint16_t *s, int n, int lo_mv, int hi_mv, int cols, int rows, int braille,
                char *out, int stride) {
	int sub_x = braille ? 2 : 1, sub_y = braille ? 4 : 1;
	int w = cols * sub_x, h = rows * sub_y;
	static uint8_t cell[64][128];   /* dots: up to 64 rows x 128 columns of characters */
	if (rows > 64) rows = 64;
	if (cols > 128) cols = 128;
	memset(cell, 0, sizeof cell);
	if (hi_mv <= lo_mv) hi_mv = lo_mv + 1;
	int prev_top = 0, prev_bot = 0;
	for (int x = 0; x < w && n > 0; x++) {
		/* this column's samples: their lowest and highest */
		int a = (int)((long)x * n / w), b = (int)((long)(x + 1) * n / w);
		if (b <= a) b = a + 1;
		if (b > n) b = n;
		int lo = 4095, hi = 0;
		for (int i = a; i < b; i++) { if (s[i] < lo) lo = s[i]; if (s[i] > hi) hi = s[i]; }
		/* to dot rows (row 0 at the top: hi_mv) */
		int top = (int)((long)(hi_mv - scope_mv(hi)) * (h - 1) / (hi_mv - lo_mv));
		int bot = (int)((long)(hi_mv - scope_mv(lo)) * (h - 1) / (hi_mv - lo_mv));
		if (top < 0) top = 0;
		if (top > h - 1) top = h - 1;
		if (bot < 0) bot = 0;
		if (bot > h - 1) bot = h - 1;
		/* joined to the column before, so a steep edge is a line */
		int t = top, u = bot;
		if (x > 0) {
			if (prev_bot < t) t = prev_bot;
			if (prev_top > u) u = prev_top;
		}
		prev_top = top;
		prev_bot = bot;
		for (int y = t; y <= u; y++) cell[y / sub_y][x / sub_x] |= braille ? (uint8_t)dot(x % 2, y % 4) : 1;
	}
	for (int r = 0; r < rows; r++) {
		char *o = out + (long)r * stride;
		int k = 0;
		for (int c = 0; c < cols && k + 4 < stride; c++) {
			if (braille) {
				unsigned v = 0x2800u + cell[r][c];
				o[k++] = (char)(0xE0 | (v >> 12));
				o[k++] = (char)(0x80 | ((v >> 6) & 0x3F));
				o[k++] = (char)(0x80 | (v & 0x3F));
			} else {
				o[k++] = cell[r][c] ? '#' : (r == rows - 1 ? '_' : ' ');
			}
		}
		o[k] = 0;
	}
}

/* ---- the console ---- */

static struct scope_app *the(void *app) { return (struct scope_app *)app; }

static const char *check(void *app, char *buf, int n) { return scope_check(the(app)->cfg, buf, n); }

static void hz_text(double hz, char *s, int n) {
	if (hz >= 1e6) snprintf(s, (size_t)n, "%.4g MHz", hz / 1e6);
	else if (hz >= 1e3) snprintf(s, (size_t)n, "%.4g kHz", hz / 1e3);
	else snprintf(s, (size_t)n, "%.4g Hz", hz);
}

static void time_text(double t, char *s, int n) {
	if (t >= 1) snprintf(s, (size_t)n, "%.3g s", t);
	else if (t >= 1e-3) snprintf(s, (size_t)n, "%.3g ms", t * 1e3);
	else snprintf(s, (size_t)n, "%.3g us", t * 1e6);
}

static void head(const struct scope_app *a, char *s, int n) {
	const struct scope_cfg *c = a->cfg;
	int g = 26 + (int)c->input;
	const char *l = tbn_board.labels ? tbn_board.labels[g] : NULL;
	char w[16], lv[16];
	time_text((double)SCOPE_SHOWN / scope_rate_hz((int)c->rate), w, sizeof w);
	snprintf(lv, sizeof lv, "%.2f V", c->level / 1000.0);
	const char *state = c->hold ? "held" : !a->v.s ? "starting" : a->v.waiting ? "waiting for it" :
	                    a->v.triggered ? "triggered" : "free";
	char where[40];
	if (l) snprintf(where, sizeof where, "ADC%d (%s)", (int)c->input, l);
	else snprintf(where, sizeof where, "ADC%d (GPIO%d)", (int)c->input, g);
	if (c->trig == SCOPE_TRIG_NONE)
		snprintf(s, (size_t)n, "%s, %s across, no trigger: %s", where, w, state);
	else
		snprintf(s, (size_t)n, "%s, %s across, %s at %s: %s", where, w,
		         c->trig == SCOPE_TRIG_FALLING ? "falling" : "rising", lv, state);
}

static void meas(const struct scope_app *a, char *s, int n) {
	const struct scope_meas *m = &a->v.m;
	if (!a->v.s) { snprintf(s, (size_t)n, "(no capture yet)"); return; }
	char f[24] = "no frequency";
	if (m->hz > 0) hz_text(m->hz, f, sizeof f);
	snprintf(s, (size_t)n, "min %.2f V  max %.2f V  mean %.2f V  p-p %.2f V  %s", m->min_mv / 1000.0,
	         m->max_mv / 1000.0, m->mean_mv / 1000.0, (m->max_mv - m->min_mv) / 1000.0, f);
}

static void span(const struct scope_app *a, int *lo, int *hi) {
	*lo = 0;
	*hi = SCOPE_MV;
	if (a->cfg->range == SCOPE_RANGE_FIT && a->v.s) {
		int pad = (a->v.m.max_mv - a->v.m.min_mv) / 8 + 20;
		*lo = a->v.m.min_mv - pad;
		*hi = a->v.m.max_mv + pad;
		if (*lo < 0) *lo = 0;
		if (*hi > SCOPE_MV) *hi = SCOPE_MV;
	}
}

void scope_status_lines(void *app, char lines[][TBN_LINE], int max) {
	struct scope_app *a = the(app);
	if (max < 3) return;
	head(a, lines[0], TBN_LINE);
	meas(a, lines[1], TBN_LINE);
	int rows = max - 2;
	if (a->v.s) {
		int lo, hi;
		span(a, &lo, &hi);
		scope_plot(a->v.s, SCOPE_SHOWN, lo, hi, TBUI_INNER - 2, rows, a->braille, lines[2], TBN_LINE);
	} else {
		snprintf(lines[3], TBN_LINE, "W: the big view. On the second serial port: the samples, as text.");
	}
}

void scope_page(struct scope_app *a) {
	char *o = a->page;
	int n = 0, max = (int)sizeof a->page;
	static char rows[17][TBN_LINE];
	char line[TBN_LINE];
	int lo, hi;
	span(a, &lo, &hi);
	meas(a, line, sizeof line);
	n += snprintf(o + n, (size_t)(max - n), "%s\r\n", line);
	if (a->v.s) scope_plot(a->v.s, SCOPE_SHOWN, lo, hi, TBUI_INNER - 2, 17, a->braille, rows[0], TBN_LINE);
	else for (int r = 0; r < 17; r++) rows[r][0] = 0;
	for (int r = 0; r < 17 && n < max - TBN_LINE; r++) n += snprintf(o + n, (size_t)(max - n), "%s\r\n", rows[r]);
	n += snprintf(o + n, (size_t)(max - n), "%.2f V at the top, %.2f V at the bottom; any key: back",
	              hi / 1000.0, lo / 1000.0);
	head(a, a->page_title, sizeof a->page_title);
}

int scope_text_header(const struct scope_app *a, char *out, int max) {
	const struct scope_cfg *c = a->cfg;
	return snprintf(out, (size_t)max, "# scope ADC%d %lu S/s %d samples mV%s\r\n", (int)c->input,
	                (unsigned long)scope_rate_hz((int)c->rate), SCOPE_SHOWN,
	                a->v.triggered ? (c->trig == SCOPE_TRIG_FALLING ? " falling" : " rising") : "");
}

static int command(void *app, struct tbn_form *f, const char *cmd, const char *arg, enum tbn_act *act) {
	struct scope_app *a = the(app);
	(void)arg;
	*act = TBN_ACT_NONE;
	if (strcmp(cmd, "w") && strcmp(cmd, "W") && strcmp(cmd, "wave")) return 0;
	scope_page(a);
	tbn_form_page(f, a->page_title, a->page);
	return 1;
}

static struct tbn_field fields[6];

static const char help[] =
	"Toolbench scope: the ADC as a slow oscilloscope, 0 to 3.3 V, 12 bits.\r\n"
	"  W              the big view (any key: back)\r\n"
	"  rate 100k      samples a second: 500k down to 1k\r\n"
	"  trigger rising, level 1650 (mV), range fit, hold / run\r\n"
	"The second serial port sends each capture as text: a # line, then a\r\n"
	"sample (mV) a line, for scripts and plots.\r\n";

struct tbn_tool scope_tool = {
	.name = "scope",
	.what = "oscilloscope (ADC)",
	.fields = fields,
	.nfields = 6,
	.help = help,
	.check = check,
	.status_title = "Scope",
	.status = scope_status_lines,
	.command = command,
	.form_rows = 3,
	.keys = "wW",
};

void scope_console_bind(struct scope_cfg *c, const char *version) {
	fields[0] = (struct tbn_field){ "input", "Input", TBN_CHOICE, (int *)&c->input, 0, 3, input_c, input_s, NULL, NULL };
	fields[1] = (struct tbn_field){ "rate", "Rate", TBN_CHOICE, (int *)&c->rate, 0, SCOPE_RATES - 1, rate_c, rate_s, NULL, NULL };
	fields[2] = (struct tbn_field){ "range", "Range", TBN_CHOICE, (int *)&c->range, 0, 1, range_c, range_s, NULL, NULL };
	fields[3] = (struct tbn_field){ "trigger", "Trigger", TBN_CHOICE, (int *)&c->trig, 0, 3, trig_c, NULL, NULL, NULL };
	fields[4] = (struct tbn_field){ "level", "Level", TBN_NUMBER, (int *)&c->level, 0, SCOPE_MV, NULL, NULL, level_steps, "mV" };
	fields[5] = (struct tbn_field){ "run", "Run", TBN_CHOICE, (int *)&c->hold, 0, 1, hold_c, NULL, NULL, NULL };
	scope_tool.board = tbn_board.name;
	scope_tool.reserved = tbn_board.reserved;
	scope_tool.labels = tbn_board.labels;
	scope_tool.version = version;
	(void)raw_of;
}

int scope_level_raw(const struct scope_cfg *c);
int scope_level_raw(const struct scope_cfg *c) { return raw_of((int)c->level); }
