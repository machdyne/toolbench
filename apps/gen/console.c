/*
 * Toolbench gen: its settings, the PWM arithmetic, its console's part (gen.h).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "gen.h"

static const char *const onoff_c[] = { "off", "on", NULL };
static const char *const gate_c[] = { "100ms", "1s", "10s", NULL };
static const char *const gate_s[] = { "0.1 s", "1 s", "10 s", NULL };
static const int32_t hz_steps[] = { 8, 10, 50, 100, 500, 1000, 5000, 10000, 50000, 100000, 500000,
                                    1000000, 5000000, 10000000, 25000000, GEN_HZ_MAX, -1 };
static const int32_t duty_steps[] = { 0, 1, 5, 10, 20, 25, 30, 40, 50, 60, 70, 75, 80, 90, 95, 99, 100, -1 };

void gen_cfg_defaults(struct gen_cfg *c) {
	*c = gen_defaults;
	c->magic = GEN_MAGIC;
	c->version = GEN_VERSION;
	c->size = sizeof *c;
}

int gen_cfg_valid(const struct gen_cfg *c) {
	if (c->magic != GEN_MAGIC || c->version != GEN_VERSION || c->size != sizeof *c) return 0;
	for (int i = 0; i < 2; i++)
		if (c->pin[i] < -1 || c->pin[i] > 29 || c->hz[i] < GEN_HZ_MIN || c->hz[i] > GEN_HZ_MAX ||
		    c->duty[i] < 0 || c->duty[i] > 100 || c->on[i] < 0 || c->on[i] > 1) return 0;
	return c->cnt >= -1 && c->cnt <= 29 && c->gate >= 0 && c->gate <= 2;
}

uint32_t gen_gate_ms(const struct gen_cfg *c) { return c->gate == GEN_GATE_100MS ? 100 : c->gate == GEN_GATE_10S ? 10000 : 1000; }

static int slice(int g) { return (g >> 1) & 7; }

const char *gen_check(const struct gen_cfg *c, char *buf, int n) {
	static const char *const out[2] = { "output A", "output B" };
	for (int i = 0; i < 2; i++)
		if (c->pin[i] >= 0 && (tbn_board.reserved >> c->pin[i] & 1)) {
			snprintf(buf, (size_t)n, "%s: GPIO%d is the board's own", out[i], (int)c->pin[i]);
			return buf;
		}
	if (c->pin[0] >= 0 && c->pin[0] == c->pin[1]) {
		snprintf(buf, (size_t)n, "GPIO%d is both outputs", (int)c->pin[0]);
		return buf;
	}
	if (c->pin[0] >= 0 && c->pin[1] >= 0 && c->on[0] && c->on[1] && slice(c->pin[0]) == slice(c->pin[1]) &&
	    c->hz[0] != c->hz[1]) {
		snprintf(buf, (size_t)n, "GPIO%d and GPIO%d share PWM slice %d: the same frequency, or other pins",
		         (int)c->pin[0], (int)c->pin[1], slice(c->pin[0]));
		return buf;
	}
	if (c->cnt >= 0) {
		if (tbn_board.reserved >> c->cnt & 1) {
			snprintf(buf, (size_t)n, "the counter: GPIO%d is the board's own", (int)c->cnt);
			return buf;
		}
		if (!(c->cnt & 1)) {
			snprintf(buf, (size_t)n, "the counter needs an odd GPIO (a PWM slice's B input), not GPIO%d", (int)c->cnt);
			return buf;
		}
		for (int i = 0; i < 2; i++)
			if (c->pin[i] >= 0 && c->on[i] && slice(c->pin[i]) == slice(c->cnt)) {
				snprintf(buf, (size_t)n, "the counter's GPIO%d shares PWM slice %d with %s", (int)c->cnt,
				         slice(c->cnt), out[i]);
				return buf;
			}
	}
	return NULL;
}

void gen_pwm_plan(uint32_t sys_hz, uint32_t hz, uint32_t duty, struct gen_pwm *p) {
	memset(p, 0, sizeof *p);
	if (!hz) hz = 1;
	/* clk_sys cycles a period, in 1/16ths (the divider's unit) */
	double cyc16 = (double)sys_hz * 16.0 / hz;
	/* the smallest divider that fits a period in 65536 counts (the finest
	 * duty), or a little more if that comes closer to the frequency */
	uint32_t first = (uint32_t)((cyc16 + 65536.0 - 1) / 65536.0);
	if (first < 16) first = 16;
	double best = -1;
	for (uint32_t div16 = first; div16 <= 4095 && div16 < first + 256; div16++) {
		double counts = cyc16 / div16;
		uint32_t top = counts < 2 ? 1 : (uint32_t)(counts + 0.5) - 1;
		if (top > 65535) continue;
		double got = (double)sys_hz * 16.0 / ((double)div16 * (top + 1));
		double err = got > hz ? got - hz : hz - got;
		if (best < 0 || err < best - 1e-9 * hz) {
			best = err;
			p->div16 = div16;
			p->top = top;
			p->hz = got;
		}
		if (err < 1e-9 * hz) break;
		if (top < 1000 && div16 > first) break;         /* coarse duty: not worth it */
	}
	if (!p->div16) { p->div16 = 4095; p->top = 65535; p->hz = (double)sys_hz * 16.0 / (4095.0 * 65536); }
	p->level = (uint32_t)(((uint64_t)(p->top + 1) * duty + 50) / 100);
	p->duty = 100.0 * p->level / (p->top + 1);
}

void gen_hz_text(double hz, char *s, int n) {
	if (hz >= 1e6) snprintf(s, (size_t)n, "%.4g MHz", hz / 1e6);
	else if (hz >= 1e3) snprintf(s, (size_t)n, "%.4g kHz", hz / 1e3);
	else snprintf(s, (size_t)n, "%.4g Hz", hz);
}

static void period_text(double hz, char *s, int n) {
	double t = 1.0 / hz;
	if (t >= 1) snprintf(s, (size_t)n, "%.4g s", t);
	else if (t >= 1e-3) snprintf(s, (size_t)n, "%.4g ms", t * 1e3);
	else if (t >= 1e-6) snprintf(s, (size_t)n, "%.4g us", t * 1e6);
	else snprintf(s, (size_t)n, "%.4g ns", t * 1e9);
}

/* ---- the console ---- */

static struct gen_app *the(void *app) { return (struct gen_app *)app; }

static const char *check(void *app, char *buf, int n) { return gen_check(the(app)->cfg, buf, n); }

static void where(char *s, int n, int g) {
	const char *l = g >= 0 && tbn_board.labels && g <= 29 ? tbn_board.labels[g] : NULL;
	if (l) snprintf(s, (size_t)n, "GPIO%d (%s)", g, l);
	else snprintf(s, (size_t)n, "GPIO%d", g);
}

void gen_status_lines(void *app, char lines[][TBN_LINE], int max) {
	struct gen_app *a = the(app);
	const struct gen_cfg *c = a->cfg;
	int row = 0;
	for (int i = 0; i < 2 && row < max; i++) {
		char w[32], f[24], asked[24];
		if (!c->on[i] || c->pin[i] < 0) {
			snprintf(lines[row++], TBUI_INNER + 1, "%c: off", 'A' + i);
			continue;
		}
		struct gen_pwm p;
		gen_pwm_plan(a->sys_hz, (uint32_t)c->hz[i], (uint32_t)c->duty[i], &p);
		where(w, sizeof w, (int)c->pin[i]);
		gen_hz_text(p.hz, f, sizeof f);
		gen_hz_text(c->hz[i], asked, sizeof asked);
		if (p.hz > c->hz[i] * 1.0005 || p.hz < c->hz[i] * 0.9995)
			snprintf(lines[row++], TBUI_INNER + 1, "%c: %s (%s asked), %.1f %% high, on %s", 'A' + i, f, asked, p.duty, w);
		else
			snprintf(lines[row++], TBUI_INNER + 1, "%c: %s, %.1f %% high, on %s", 'A' + i, f, p.duty, w);
	}
	if (row < max) {
		char w[32], f[24], t[24];
		const struct gen_count *k = &a->count;
		if (c->cnt < 0) snprintf(lines[row++], TBUI_INNER + 1, "Counter: off");
		else {
			where(w, sizeof w, (int)c->cnt);
			if (!k->have) snprintf(lines[row++], TBUI_INNER + 1, "Counter on %s: measuring ...", w);
			else if (k->hz < 0.5) snprintf(lines[row++], TBUI_INNER + 1, "Counter on %s: no edges", w);
			else {
				gen_hz_text(k->hz, f, sizeof f);
				period_text(k->hz, t, sizeof t);
				if (k->duty >= 0)
					snprintf(lines[row++], TBUI_INNER + 1, "Counter on %s: %s, period %s, %.1f %% high", w, f, t, k->duty);
				else
					snprintf(lines[row++], TBUI_INNER + 1, "Counter on %s: %s, period %s", w, f, t);
			}
		}
	}
	if (row < max && c->cnt >= 0) {
		const char *g = c->gate == GEN_GATE_100MS ? "0.1 s" : c->gate == GEN_GATE_10S ? "10 s" : "1 s";
		double res = 1000.0 / gen_gate_ms(c);
		snprintf(lines[row++], TBUI_INNER + 1, "  (gate %s: within %g Hz; %lu measured)", g, res, (unsigned long)a->count.gates);
	}
	if (row < max) row++;
	if (row < max) snprintf(lines[row++], TBUI_INNER + 1, "Outputs " GEN_RANGE_TEXT "; the counter to " GEN_COUNT_MAX_TEXT "; 3.3 V.");
	if (row < max) snprintf(lines[row++], TBUI_INNER + 1, "Quickly: `:out a 2.5k 25` (2.5 kHz, 25 %%), `:out b 1m`, `:out b off`.");
}

/* a frequency typed with a suffix: 2.5k, 1m, 100 */
static long parse_hz(const char *s) {
	char *e;
	double v = strtod(s, &e);
	if (e == s) return -1;
	if (*e == 'k' || *e == 'K') v *= 1e3, e++;
	else if (*e == 'm' || *e == 'M') v *= 1e6, e++;
	if (!strncasecmp(e, "hz", 2)) e += 2;
	if (*e) return -1;
	return (long)(v + 0.5);
}

/* `out a 2.5k 25`, `out b off`, `out b on` (not `b`: that is the bootloader) */
static int command(void *app, struct tbn_form *f, const char *cmd, const char *arg, enum tbn_act *act) {
	struct gen_app *a = the(app);
	struct gen_cfg *c = a->cfg;
	*act = TBN_ACT_NONE;
	if (strcasecmp(cmd, "out")) return 0;
	char w0[8] = "", w1[24] = "", w2[24] = "";
	sscanf(arg, "%7s %23s %23s", w0, w1, w2);
	int i = !strcasecmp(w0, "a") ? 0 : !strcasecmp(w0, "b") ? 1 : -1;
	if (i < 0) { tbn_form_message(f, "out a ..., out b ... (a frequency and a duty, on, off)", 1); return 1; }
	struct gen_cfg was = *c;
	if (!strcasecmp(w1, "off")) c->on[i] = 0;
	else if (!strcasecmp(w1, "on") || !w1[0]) c->on[i] = 1;
	else {
		long hz = parse_hz(w1);
		if (hz < GEN_HZ_MIN || hz > GEN_HZ_MAX) {
			tbn_form_message(f, "a frequency from " GEN_RANGE_TEXT " (2.5k, 1m)", 1);
			return 1;
		}
		c->hz[i] = (int32_t)hz;
		c->on[i] = 1;
		if (w2[0]) {
			long d = strtol(w2, NULL, 10);
			if (d < 0 || d > 100) { *c = was; tbn_form_message(f, "a duty from 0 to 100 (percent)", 1); return 1; }
			c->duty[i] = (int32_t)d;
		}
	}
	char buf[100];
	const char *why = gen_check(c, buf, sizeof buf);
	if (why) {
		*c = was;
		snprintf(buf + strlen(buf), sizeof buf - strlen(buf), " (not changed)");
		tbn_form_message(f, why, 1);
		return 1;
	}
	*act = TBN_ACT_APPLY;
	tbn_form_changed(f);
	return 1;
}

static struct tbn_field fields[10];

static const char help[] =
	"Toolbench gen: two square waves (PWM) and a frequency counter.\r\n"
	"  out a 2.5k 25  output A at 2.5 kHz, 25 % high (out a 1m: 1 MHz)\r\n"
	"  out b 100      output B at 100 Hz; out b off, out b on\r\n"
	"The counter's input must be an odd GPIO (a PWM slice's B input), on a\r\n"
	"slice no running output uses. Wire an output to it to check it.\r\n";

struct tbn_tool gen_tool = {
	.name = "gen",
	.what = "signal generator",
	.fields = fields,
	.nfields = 10,
	.help = help,
	.check = check,
	.status_title = "Outputs and counter",
	.status = gen_status_lines,
	.command = command,
};

void gen_console_bind(struct gen_cfg *c, const char *version) {
	fields[0] = (struct tbn_field){ "aon", "Output A", TBN_CHOICE, (int *)&c->on[0], 0, 1, onoff_c, NULL, NULL, NULL };
	fields[1] = (struct tbn_field){ "apin", "A pin", TBN_PIN, (int *)&c->pin[0], -1, 29, NULL, NULL, NULL, NULL };
	fields[2] = (struct tbn_field){ "ahz", "A frequency", TBN_NUMBER, (int *)&c->hz[0], GEN_HZ_MIN, GEN_HZ_MAX, NULL, NULL, hz_steps, "Hz" };
	fields[3] = (struct tbn_field){ "aduty", "A duty", TBN_NUMBER, (int *)&c->duty[0], 0, 100, NULL, NULL, duty_steps, "%" };
	fields[4] = (struct tbn_field){ "counter", "Counter pin", TBN_PIN, (int *)&c->cnt, -1, 29, NULL, NULL, NULL, NULL };
	fields[5] = (struct tbn_field){ "gate", "Gate", TBN_CHOICE, (int *)&c->gate, 0, 2, gate_c, gate_s, NULL, NULL };
	fields[6] = (struct tbn_field){ "bon", "Output B", TBN_CHOICE, (int *)&c->on[1], 0, 1, onoff_c, NULL, NULL, NULL };
	fields[7] = (struct tbn_field){ "bpin", "B pin", TBN_PIN, (int *)&c->pin[1], -1, 29, NULL, NULL, NULL, NULL };
	fields[8] = (struct tbn_field){ "bhz", "B frequency", TBN_NUMBER, (int *)&c->hz[1], GEN_HZ_MIN, GEN_HZ_MAX, NULL, NULL, hz_steps, "Hz" };
	fields[9] = (struct tbn_field){ "bduty", "B duty", TBN_NUMBER, (int *)&c->duty[1], 0, 100, NULL, NULL, duty_steps, "%" };
	gen_tool.board = tbn_board.name;
	gen_tool.reserved = tbn_board.reserved;
	gen_tool.labels = tbn_board.labels;
	gen_tool.version = version;
}
