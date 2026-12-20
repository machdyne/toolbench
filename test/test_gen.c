/*
 * Toolbench gen: host tests (make -C test): the PWM arithmetic across the
 * range, the pins' and slices' rules, and the console.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "gen.h"
#include "vt.h"

static int checks, failed;
#define CHECK(c) do { checks++; if (!(c)) { failed++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
#define CHECKF(c, ...) do { checks++; if (!(c)) { failed++; printf("FAIL %s:%d: %s: ", __FILE__, __LINE__, #c); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void test_pwm(void) {
	struct gen_pwm p;
	const uint32_t sys = 125000000;
	/* every frequency from 8 Hz up: within 0.1 % up to 100 kHz (16-bit counts), and the hardware's limits */
	static const uint32_t f[] = { 8, 10, 50, 60, 100, 440, 1000, 1234, 9999, 10000, 38000, 100000,
	                              440000, 1000000, 2500000, 10000000, 31250000, 62500000 };
	for (unsigned i = 0; i < sizeof f / sizeof f[0]; i++) {
		gen_pwm_plan(sys, f[i], 50, &p);
		double err = fabs(p.hz - f[i]) / f[i];
		CHECKF(p.div16 >= 16 && p.div16 <= 4095 && p.top >= 1 && p.top <= 65535, "%u Hz: div16 %u top %u", f[i], p.div16, p.top);
		CHECKF(f[i] > 100000 || err < 0.001, "%u Hz: got %.3f", f[i], p.hz);
		/* what the hardware does with these: the same frequency */
		double hw = sys * 16.0 / ((double)p.div16 * (p.top + 1));
		CHECK(fabs(hw - p.hz) < 1e-6 * p.hz);
	}
	/* the slowest uses the most divider, the fastest none */
	gen_pwm_plan(sys, 8, 50, &p);
	CHECK(p.div16 > 3700 && p.top > 60000);
	gen_pwm_plan(sys, 62500000, 50, &p);
	CHECK(p.div16 == 16 && p.top == 1 && p.level == 1 && p.duty == 50.0);
	/* the RP2350's 150 MHz: 9 Hz to 75 MHz (its build's range), round ones exact */
	static const uint32_t f2[] = { 9, 10, 100, 1000, 10000, 100000, 1000000, 25000000, 75000000 };
	for (unsigned i = 0; i < sizeof f2 / sizeof f2[0]; i++) {
		gen_pwm_plan(150000000, f2[i], 50, &p);
		CHECKF(p.div16 >= 16 && p.div16 <= 4095 && fabs(p.hz - f2[i]) / f2[i] < 0.001, "150 MHz, %u Hz: got %.3f", f2[i], p.hz);
	}
	gen_pwm_plan(150000000, 75000000, 50, &p);
	CHECK(p.div16 == 16 && p.top == 1);
	gen_pwm_plan(150000000, 8, 50, &p);             /* below its slowest: the slowest it has */
	CHECK(p.hz > 8.9 && p.hz < 9.0);
	/* 1 kHz: a divider of 2 (125000 cycles do not fit 16 bits), exact */
	gen_pwm_plan(sys, 1000, 25, &p);
	CHECK(p.hz == 1000.0 && p.duty == 25.0);
	/* duty: 0 and 100 are flat lines; fine steps where the counts allow */
	gen_pwm_plan(sys, 1000, 0, &p);
	CHECK(p.level == 0 && p.duty == 0);
	gen_pwm_plan(sys, 1000, 100, &p);
	CHECK(p.level == p.top + 1 && p.duty == 100.0);
	gen_pwm_plan(sys, 10000000, 33, &p);
	CHECKF(fabs(p.duty - 33) < 10, "10 MHz, 33 %%: %.1f %% (%u of %u)", p.duty, p.level, p.top + 1);

	char s[32];
	gen_hz_text(1000, s, sizeof s); CHECK(!strcmp(s, "1 kHz"));
	gen_hz_text(62500000, s, sizeof s); CHECK(!strcmp(s, "62.5 MHz"));
	gen_hz_text(7.5, s, sizeof s); CHECK(!strcmp(s, "7.5 Hz"));
}

static void test_rules(void) {
	struct gen_cfg c;
	char b[120];
	gen_cfg_defaults(&c);
	CHECK(gen_cfg_valid(&c) && gen_check(&c, b, sizeof b) == NULL);
	/* the counter: odd GPIOs only (a slice's B input) */
	c.cnt = 14;
	CHECK(gen_check(&c, b, sizeof b) && strstr(b, "odd GPIO"));
	c.cnt = 15;
	/* the counter on a running output's slice: GPIO18 and 19 are slice 1, as output A (19) */
	c.cnt = 19 - 0;
	c.pin[0] = 18;
	CHECK(gen_check(&c, b, sizeof b) && strstr(b, "shares PWM slice 1 with output A"));
	c.on[0] = 0;
	CHECK(gen_check(&c, b, sizeof b) == NULL);         /* off: free */
	gen_cfg_defaults(&c);
	/* two outputs on one slice: the same frequency, or other pins */
	c.pin[1] = 18; c.on[1] = 1; c.hz[1] = 2000;
	CHECK(gen_check(&c, b, sizeof b) && strstr(b, "share PWM slice 1"));
	c.hz[1] = 1000;
	CHECK(gen_check(&c, b, sizeof b) == NULL);
	c.pin[1] = 19;
	CHECK(gen_check(&c, b, sizeof b) && strstr(b, "both outputs"));
	c.pin[1] = 21;
	CHECK(gen_check(&c, b, sizeof b) && strstr(b, "board's own"));
	gen_cfg_defaults(&c);
	c.hz[0] = 3;
	CHECK(!gen_cfg_valid(&c));
}

static struct vt vt;
static void out(void *ctx, const char *s) { (void)ctx; vt_feed(&vt, s); }
static int row_has(int r, const char *s) { return strstr(vt_row(&vt, r), s) != 0; }
static enum tbn_act keys(struct tbn_form *f, const char *s) {
	enum tbn_act a = TBN_ACT_NONE;
	for (; *s; s++) { enum tbn_act x = tbn_form_key(f, *s); if (x != TBN_ACT_NONE) a = x; }
	return a;
}

static void test_console(void) {
	static struct tbn_form f;
	static struct gen_cfg c;
	gen_cfg_defaults(&c);
	struct gen_app app = { &c, 125000000, { 0, 0, -1, 0 } };
	gen_console_bind(&c, "1.0");
	c.ui = TBUI_FULL;
	vt_init(&vt);
	tbn_form_init(&f, &gen_tool, &app, &c.ui, &c.theme, 1, out, NULL);
	tbn_form_terminal(&f);
	CHECK(vt.bad == 0 && vt_unpainted(&vt) == 0 && vt_count_bg(&vt, 5, 27) >= 20 && vt_at(&vt, 13, 6)->fg != 203);
	CHECK(row_has(1, "gen 1.0") && row_has(1, "signal generator"));
	CHECK(row_has(5, "Output A") && row_has(5, " on ") && row_has(5, "Output B") && row_has(5, " off "));
	CHECK(row_has(6, "GPIO19 (PMOD 1)") && row_has(6, "GPIO17 (PMOD 2)") && row_has(7, "1000 Hz") && row_has(8, "50 %"));
	CHECK(row_has(9, "Counter pin") && row_has(9, "GPIO15 (PMOD 3)") && row_has(10, "Gate") && row_has(10, "1 s"));
	CHECK(row_has(13, "A: 1 kHz, 50.0 % high, on GPIO19 (PMOD 1)") && row_has(14, "B: off"));
	CHECK(row_has(15, "Counter on GPIO15 (PMOD 3): measuring"));
	/* the quick command */
	CHECK(keys(&f, ":out a 2.5k 25\r") == TBN_ACT_APPLY && c.hz[0] == 2500 && c.duty[0] == 25);
	CHECK(row_has(13, "A: 2.5 kHz, 25.0 % high"));
	CHECK(keys(&f, ":out b 1m\r") == TBN_ACT_APPLY && c.on[1] && c.hz[1] == 1000000 && row_has(14, "B: 1 MHz"));
	CHECK(keys(&f, ":out b 3\r") == TBN_ACT_NONE && c.hz[1] == 1000000 && row_has(22, "a frequency from 8"));
	CHECK(keys(&f, ":out b off\r") == TBN_ACT_APPLY && !c.on[1] && row_has(14, "B: off"));
	CHECK(keys(&f, ":out c 1k\r") == TBN_ACT_NONE && row_has(22, "out a ..., out b"));
	/* a frequency the divider cannot make exactly: what it makes, and what was asked */
	CHECK(keys(&f, ":ahz 7777777\r") == TBN_ACT_APPLY && row_has(13, "MHz asked)"));
	/* the counter on an even pin: refused; an odd one on output A's slice: refused */
	CHECK(keys(&f, ":counter gpio14\r") == TBN_ACT_NONE && c.cnt == 15 && row_has(22, "odd GPIO"));
	CHECK(keys(&f, ":counter gpio13\r") == TBN_ACT_APPLY && c.cnt == 13);
	CHECK(keys(&f, ":apin gpio12\r") == TBN_ACT_NONE && row_has(22, "shares PWM slice 6"));
	/* a reading */
	app.count = (struct gen_count){ 1, 999.98, 24.9, 7 };
	tbn_form_status(&f);
	CHECK(row_has(15, "Counter on GPIO13 (PMOD 4): 1000 Hz, period 1 ms, 24.9 % high"));
	CHECK(row_has(16, "(gate 1 s: within 1 Hz; 7 measured)"));
	app.count = (struct gen_count){ 1, 0, -1, 8 };
	tbn_form_status(&f);
	CHECK(row_has(15, "no edges"));
	CHECK(keys(&f, ":gate 10s\r") == TBN_ACT_APPLY && c.gate == GEN_GATE_10S && row_has(16, "within 0.1 Hz"));
	CHECK(vt.bad == 0 && vt_unpainted(&vt) == 0);
	/* `b` alone is still the bootloader */
	CHECK(keys(&f, "b") == TBN_ACT_NONE && tbn_form_tick(&f, 200) == TBN_ACT_BOOTLOADER);
}

int main(void) {
	test_pwm();
	test_rules();
	test_console();
	printf("gen tests: %d checks, %d failed\n", checks, failed);
	return failed ? 1 : 0;
}
