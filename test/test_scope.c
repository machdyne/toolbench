/*
 * Toolbench scope: host tests (make -C test): the trigger, the
 * measurements, the plot (Braille and ASCII), and the console with its
 * small plot and its big view, as a VT100 shows them.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "scope.h"
#include "vtb.h"

static int checks, failed;
#define CHECK(c) do { checks++; if (!(c)) { failed++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
#define CHECKF(c, ...) do { checks++; if (!(c)) { failed++; printf("FAIL %s:%d: %s: ", __FILE__, __LINE__, #c); printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint16_t s[SCOPE_TAKEN];
static int raw(int mv) { return (mv * 4096 + 1650) / 3300; }

/* a square wave: lo/hi mV, a period of `per` samples, starting high at `phase` */
static void square(int lo, int hi, int per, int phase) {
	for (int i = 0; i < SCOPE_TAKEN; i++) s[i] = (uint16_t)raw(((i + per - phase % per) % per) < per / 2 ? hi : lo);
}

static void test_trigger(void) {
	square(500, 2500, 100, 30);             /* low 0-29, high 30-79, low 80-129, high from 130 */
	int lv = raw(1650);
	CHECK(scope_trigger(s, 0, SCOPE_TAKEN, lv, 80, 1) == 30);      /* the first rise after a low */
	CHECK(scope_trigger(s, 0, SCOPE_TAKEN, lv, 80, 0) == 80);
	CHECK(scope_trigger(s, 31, SCOPE_TAKEN, lv, 80, 1) == 130);
	CHECK(scope_trigger(s, 30, SCOPE_TAKEN, lv, 80, 1) == 130);     /* starting high: not armed until low */
	/* a level above the signal: none */
	CHECK(scope_trigger(s, 0, SCOPE_TAKEN, raw(3000), 80, 1) == -1);
	/* noise around the level does not trigger, a real rise does */
	for (int i = 0; i < 400; i++) s[i] = (uint16_t)(lv + ((i % 2) ? 30 : -30));
	for (int i = 400; i < 500; i++) s[i] = (uint16_t)raw(300);
	for (int i = 500; i < 600; i++) s[i] = (uint16_t)raw(3000);
	CHECK(scope_trigger(s, 0, 600, lv, 80, 1) == 500);
}

static void test_measure(void) {
	struct scope_meas m;
	square(500, 2500, 100, 0);              /* 1 kHz at 100 kS/s */
	scope_measure(s, SCOPE_SHOWN, 100000, &m);
	/* (14.4 periods: the mean leans to the part period) */
	CHECKF(abs(m.min_mv - 500) <= 1 && abs(m.max_mv - 2500) <= 1 && abs(m.mean_mv - 1500) <= 40,
	       "%d %d %d", m.min_mv, m.max_mv, m.mean_mv);
	CHECKF(fabs(m.hz - 1000) < 1, "%f", m.hz);
	/* a sine: its frequency too */
	for (int i = 0; i < SCOPE_SHOWN; i++) s[i] = (uint16_t)raw((int)(1650 + 1200 * sin(2 * M_PI * i / 37.0)));
	scope_measure(s, SCOPE_SHOWN, 100000, &m);
	CHECKF(fabs(m.hz - 100000 / 37.0) < 10, "%f", m.hz);
	CHECK(m.min_mv >= 440 && m.min_mv <= 460 && m.max_mv >= 2840 && m.max_mv <= 2860);
	/* flat: no frequency */
	for (int i = 0; i < SCOPE_SHOWN; i++) s[i] = (uint16_t)raw(1000 + (i % 3));
	scope_measure(s, SCOPE_SHOWN, 100000, &m);
	CHECK(m.hz == 0 && abs(m.mean_mv - 1001) <= 2);
}

static char plot[20][TBN_LINE];

static int count_dots(const char *line) {
	int n = 0;
	for (const unsigned char *p = (const unsigned char *)line; *p; p += 3) {
		unsigned v = ((p[0] & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F);
		for (unsigned b = v & 0xFF; b; b >>= 1) n += b & 1;
	}
	return n;
}

static void test_plot(void) {
	/* 0 V: the bottom row; 3.3 V: the top row */
	for (int i = 0; i < SCOPE_SHOWN; i++) s[i] = 0;
	scope_plot(s, SCOPE_SHOWN, 0, 3300, 72, 8, 0, plot[0], TBN_LINE);
	CHECK(strlen(plot[0]) == 72 && strspn(plot[7], "#") == 72 && strspn(plot[0], " ") == 72);
	for (int i = 0; i < SCOPE_SHOWN; i++) s[i] = 4095;
	scope_plot(s, SCOPE_SHOWN, 0, 3300, 72, 8, 0, plot[0], TBN_LINE);
	CHECK(strspn(plot[0], "#") == 72 && strspn(plot[3], " ") == 72);
	/* Braille: 3 bytes a character, U+2800 to U+28FF; a flat line at the top: the top dots */
	scope_plot(s, SCOPE_SHOWN, 0, 3300, 72, 8, 1, plot[0], TBN_LINE);
	CHECK(strlen(plot[0]) == 216 && (unsigned char)plot[0][0] == 0xE2 && ((unsigned char)plot[0][1] & 0xFC) == 0xA0);
	CHECK(count_dots(plot[0]) == 144 && count_dots(plot[1]) == 0);
	/* a square: each edge a vertical line, joined */
	square(0, 3300, 360, 0);                /* 4 periods across */
	scope_plot(s, SCOPE_SHOWN, 0, 3300, 72, 8, 1, plot[0], TBN_LINE);
	int total = 0;
	for (int r = 0; r < 8; r++) total += count_dots(plot[r]);
	/* the top and bottom lines (144 dots), and the 7 edges inside the window, 30 dots between them each */
	CHECKF(total == 144 + 7 * 31, "%d dots", total);
	/* fit: a small signal fills the height */
	square(1600, 1700, 100, 0);
	scope_plot(s, SCOPE_SHOWN, 1580, 1720, 72, 8, 0, plot[0], TBN_LINE);
	/* 1700 mV on row 1, 1600 on row 6 of 8 (rows 0-7): most of the height */
	int top = 0, bot = 0;
	for (int c = 0; c < 72; c++) { top += plot[1][c] == '#'; bot += plot[6][c] == '#'; }
	CHECK(top > 20 && bot > 20);
}

/* ---- the console ---- */

static struct vt vt;
static void out(void *ctx, const char *t) { (void)ctx; vt_feed(&vt, t); }
static int row_has(int r, const char *t) { return strstr(vt_row(&vt, r), t) != 0; }
static enum tbn_act keys(struct tbn_form *f, const char *k) {
	enum tbn_act a = TBN_ACT_NONE;
	for (; *k; k++) { enum tbn_act x = tbn_form_key(f, *k); if (x != TBN_ACT_NONE) a = x; }
	return a;
}

static void test_console(void) {
	static struct tbn_form f;
	static struct scope_cfg c;
	static struct scope_app a;
	static uint16_t w[SCOPE_SHOWN];
	scope_cfg_defaults(&c);
	CHECK(scope_cfg_valid(&c) && c.input == 0 && c.rate == 2);
	scope_console_bind(&c, "1.0");
	a.cfg = &c;
	c.ui = TBUI_FULL;
	vt_init(&vt);
	tbn_form_init(&f, &scope_tool, &a, &c.ui, &c.theme, 1, out, NULL);
	a.braille = 1;
	tbn_form_terminal(&f);
	CHECK(vt.bad == 0 && vt_unpainted(&vt) == 0);
	CHECK(row_has(1, "scope 1.0") && row_has(1, "oscilloscope (ADC)"));
	/* three rows of settings, then a taller status box */
	CHECK(row_has(4, "Settings") && row_has(5, "Input") && row_has(5, "ADC0 (GPIO26)") && row_has(5, "Trigger"));
	CHECK(row_has(6, "Rate") && row_has(6, "100 kS/s (14 ms)") && row_has(6, "1650 mV") && row_has(7, "0 to 3.3 V"));
	CHECK(row_has(9, "Scope") && row_has(10, "ADC0 (IO 15), 14.4 ms across, rising at 1.65 V: starting"));
	CHECK(row_has(11, "(no capture yet)") && row_has(20, "mqqq"));          /* the box's bottom: row 20 */
	/* a capture: the measurements and the plot */
	for (int i = 0; i < SCOPE_SHOWN; i++) w[i] = (uint16_t)raw(((i + 50) % 100) < 50 ? 2500 : 500);
	a.v.s = w;
	a.v.triggered = 1;
	scope_measure(w, SCOPE_SHOWN, 100000, &a.v.m);
	tbn_form_status(&f);
	CHECK(row_has(10, ": triggered") && row_has(11, "min 0.50 V  max 2.50 V  mean 1.4") && row_has(11, "p-p 2.00 V  1 kHz"));
	int braille = 0;
	for (int r = 12; r <= 19; r++) for (int col = 1; col <= 80; col++) if (vt_at(&vt, r, col)->cp >= 0x2800) braille++;
	CHECKF(braille >= 8 * 72 - 10, "%d Braille characters", braille);
	CHECK(vt.bad == 0 && vt_unpainted(&vt) == 0);
	/* W: the big view; any key back */
	CHECK(keys(&f, "w") == TBN_ACT_NONE && tbn_form_tick(&f, 200) == TBN_ACT_NONE && f.page == a.page);
	CHECK(row_has(3, "ADC0 (IO 15)") && row_has(4, "min 0.50 V") && row_has(22, "3.30 V at the top, 0.00 V at the bottom"));
	braille = 0;
	for (int r = 5; r <= 21; r++) for (int col = 1; col <= 80; col++) if (vt_at(&vt, r, col)->cp >= 0x2800) braille++;
	CHECK(braille >= 17 * 72 - 10);
	CHECK(tbn_form_page_shown(&f, a.page));
	CHECK(keys(&f, "x") == TBN_ACT_NONE && !f.page && row_has(4, "Settings"));
	/* settings: fit; trigger none; a rate */
	CHECK(keys(&f, ":range fit\r") == TBN_ACT_APPLY && row_has(7, "fit the signal"));
	CHECK(keys(&f, ":trigger none\r") == TBN_ACT_APPLY && row_has(10, "no trigger"));
	CHECK(keys(&f, ":rate 1k\r") == TBN_ACT_APPLY && row_has(10, "1.44 s across"));
	CHECK(keys(&f, ":level 4000\r") == TBN_ACT_NONE && row_has(22, "0 to 3300"));
	CHECK(keys(&f, ":run hold\r") == TBN_ACT_APPLY && c.hold == 1 && row_has(10, "held"));
	CHECK(vt.bad == 0 && vt_unpainted(&vt) == 0);
	/* the text header for the second port */
	char h[80];
	a.v.triggered = 0;
	CHECK(scope_text_header(&a, h, sizeof h) > 0 && !strcmp(h, "# scope ADC0 1000 S/s 1440 samples mV\r\n"));

	/* basic: ASCII, no UTF-8 */
	c.ui = TBUI_BASIC;
	vt_init(&vt);
	tbn_form_init(&f, &scope_tool, &a, &c.ui, &c.theme, 1, out, NULL);
	a.braille = 0;
	tbn_form_terminal(&f);
	int hashes = 0;
	for (int r = 12; r <= 19; r++) hashes += row_has(r, "#");
	CHECK(vt.bad == 0 && !vt.used_utf8 && hashes >= 2);
	/* plain: lines, the plot as ASCII */
	c.ui = TBUI_PLAIN;
	vt_init(&vt);
	tbn_form_init(&f, &scope_tool, &a, &c.ui, &c.theme, 1, out, NULL);
	tbn_form_terminal(&f);
	CHECK(!vt.esc_seen && !vt.used_utf8);
}

int main(void) {
	(void)vt_count_bg;
	test_trigger();
	test_measure();
	test_plot();
	test_console();
	printf("scope tests: %d checks, %d failed\n", checks, failed);
	return failed ? 1 : 0;
}
