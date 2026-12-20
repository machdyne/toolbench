/*
 * Toolbench capture: host tests (make -C test): the SUMP protocol, the
 * trigger, the samples back, the sample clock, and the console as a
 * VT100 shows it (lib/tbn/tbn_form.c with capture's settings).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "capture.h"
#include "vt.h"

static int checks, failed;
#define CHECK(c) do { checks++; if (!(c)) { failed++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
#define CHECKF(c, ...) do { checks++; if (!(c)) { failed++; printf("FAIL %s:%d: %s: ", __FILE__, __LINE__, #c); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ---- SUMP ---- */

static enum sump_ev feed(struct sump *s, const uint8_t *b, int n) {
	enum sump_ev e = SUMP_NONE;
	for (int i = 0; i < n; i++) { enum sump_ev r = sump_byte(s, b[i]); if (r != SUMP_NONE) e = r; }
	return e;
}

static enum sump_ev longcmd(struct sump *s, uint8_t c, uint32_t v) {
	uint8_t b[5] = { c, (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24) };
	return feed(s, b, 5);
}

static void test_sump(void) {
	struct sump s;
	sump_init(&s);
	CHECK(sump_byte(&s, 0x00) == SUMP_RESET && sump_byte(&s, 0x02) == SUMP_ID);
	CHECK(sump_byte(&s, 0x04) == SUMP_META && sump_byte(&s, 0x01) == SUMP_RUN);
	CHECK(sump_byte(&s, 0x11) == SUMP_OTHER && sump_byte(&s, 0x13) == SUMP_OTHER);
	/* a long command: nothing until its fifth byte */
	CHECK(sump_byte(&s, 0x80) == SUMP_NONE && sump_byte(&s, 99) == SUMP_NONE);
	CHECK(sump_byte(&s, 0) == SUMP_NONE && sump_byte(&s, 0) == SUMP_NONE && sump_byte(&s, 0) == SUMP_SET);
	CHECK(s.divider == 99);
	CHECK(longcmd(&s, 0x80, 0xFF000001) == SUMP_SET && s.divider == 1);       /* 24 bits */
	/* sigrok's counts: 8192 samples, 25% before the trigger: delay 6144 */
	CHECK(longcmd(&s, 0x81, (uint32_t)((6144 / 4 - 1) << 16 | (8192 / 4 - 1))) == SUMP_SET);
	CHECK(s.read == 8192 && s.delay == 6144);
	CHECK(longcmd(&s, 0x84, 100000 / 4 - 1) == SUMP_SET && s.read == 100000);
	CHECK(longcmd(&s, 0x83, 50000 / 4 - 1) == SUMP_SET && s.delay == 50000);
	CHECK(longcmd(&s, 0x82, 0x38) == SUMP_SET && s.flags == 0x38);
	CHECK(sump_groups(&s, 2) == 1 && sump_groups(&s, 4) == 1);                 /* groups 1-3 off */
	CHECK(longcmd(&s, 0x82, 0x00) == SUMP_SET && sump_groups(&s, 2) == 3);
	CHECK(longcmd(&s, 0xC4, 0x0F) == SUMP_SET && longcmd(&s, 0xC5, 0x05) == SUMP_SET);
	CHECK(longcmd(&s, 0xC6, SUMP_START | 1 << 16) == SUMP_SET);
	CHECK(s.stage[1].mask == 0x0F && s.stage[1].value == 0x05 && (s.stage[1].config & SUMP_START));
	CHECK(longcmd(&s, 0xC3, 0) == SUMP_OTHER);
	/* five resets bring a half-sent long command back in step */
	sump_byte(&s, 0x80); sump_byte(&s, 7);
	enum sump_ev e = SUMP_NONE;
	for (int i = 0; i < 5; i++) { enum sump_ev r = sump_byte(&s, 0); if (r != SUMP_NONE) e = r; }
	CHECK(e == SUMP_RESET && s.n == 0);
	CHECK(sump_byte(&s, 0x02) == SUMP_ID);

	/* the metadata */
	uint8_t m[200];
	size_t n = sump_meta(m, sizeof m, "Toolbench capture", "1.0", 8, 196608, 100000000);
	CHECK(n > 0 && m[0] == 0x01 && !strcmp((char *)m + 1, "Toolbench capture"));
	size_t at = 1 + strlen("Toolbench capture") + 1;
	CHECK(m[at] == 0x02 && !strcmp((char *)m + at + 1, "1.0"));
	at += 1 + 4;
	CHECK(m[at] == 0x20 && m[at + 4] == 8);
	CHECK(m[at + 5] == 0x21 && m[at + 7] == 0x03 && m[at + 8] == 0x00 && m[at + 9] == 0x00);   /* 0x00030000 */
	CHECK(m[at + 10] == 0x23 && m[at + 11] == 0x05 && m[at + 12] == 0xF5 && m[at + 13] == 0xE1 && m[at + 14] == 0x00);
	CHECK(m[at + 15] == 0x24 && m[at + 19] == 2 && m[at + 20] == 0 && n == at + 21);
	CHECK(sump_meta(m, 10, "x", "y", 8, 1, 1) == 0);
}

/* ---- the trigger ---- */

static uint8_t ring[4096];

static void test_trigger(void) {
	struct sump s;
	struct trig t;
	sump_init(&s);
	/* no stages: at once */
	trig_setup(&t, &s, 0xFF);
	CHECK(t.n == 0 && trig_scan(&t, ring, 4096, 1, 17, 100) == 17);

	/* one stage, 8 channels: channel 3 high; found wherever it is in a word */
	s.stage[0] = (struct sump_stage){ 0x08, 0x08, SUMP_START };
	for (int pos = 0; pos < 40; pos++) {
		memset(ring, 0, sizeof ring);
		ring[200 + pos] = 0x08;
		ring[300] = 0x08;
		trig_setup(&t, &s, 0xFF);
		CHECK(t.n == 1);
		int64_t r = trig_scan(&t, ring, 4096, 1, 0, 4096);
		CHECKF(r == 200 + pos, "pos %d: %lld", pos, (long long)r);
	}
	/* in pieces, from odd places */
	memset(ring, 0x01, sizeof ring);
	ring[1001] = 0x09;
	trig_setup(&t, &s, 0xFF);
	CHECK(trig_scan(&t, ring, 4096, 1, 3, 500) == -1 && trig_scan(&t, ring, 4096, 1, 500, 1001) == -1);
	CHECK(trig_scan(&t, ring, 4096, 1, 1001, 1002) == 1001);
	/* the ring wraps: absolute samples past its size */
	memset(ring, 0, sizeof ring);
	ring[5] = 0x08;
	trig_setup(&t, &s, 0xFF);
	CHECK(trig_scan(&t, ring, 4096, 1, 4096 * 3 + 1, 4096 * 4) == 4096 * 3 + 5);
	/* a zero: channel 0 low among highs */
	memset(ring, 0xFF, sizeof ring);
	ring[77] = 0xFE;
	s.stage[0] = (struct sump_stage){ 0x01, 0x00, SUMP_START };
	trig_setup(&t, &s, 0xFF);
	CHECK(trig_scan(&t, ring, 4096, 1, 0, 4096) == 77);
	/* two stages: the second only counts after the first */
	memset(ring, 0, sizeof ring);
	ring[10] = 0x02;                /* the second stage's pattern, too early */
	ring[50] = 0x01;                /* the first stage */
	ring[60] = 0x02;                /* the second: the trigger */
	s.stage[0] = (struct sump_stage){ 0x01, 0x01, 0 << 16 };
	s.stage[1] = (struct sump_stage){ 0x02, 0x02, 1 << 16 | SUMP_START };
	trig_setup(&t, &s, 0xFF);
	CHECK(t.n == 2 && trig_scan(&t, ring, 4096, 1, 0, 55) == -1 && t.at == 1);
	CHECK(trig_scan(&t, ring, 4096, 1, 55, 4096) == 60);
	/* the stage after "start" is not used; nor are channels the capture does not have */
	s.stage[0].config = SUMP_START;
	trig_setup(&t, &s, 0xFF);
	CHECK(t.n == 1 && trig_scan(&t, ring, 4096, 1, 0, 4096) == 50);
	s.stage[0] = (struct sump_stage){ 0x100, 0x100, SUMP_START };	/* channel 8: an 8-channel capture has none */
	memset(&s.stage[1], 0, sizeof s.stage[1]);
	trig_setup(&t, &s, 0xFF);
	CHECK(t.n == 0);
	/* 16 channels: channel 9 high */
	s.stage[0] = (struct sump_stage){ 0x200, 0x200, SUMP_START };
	memset(ring, 0, sizeof ring);
	for (int pos = 0; pos < 6; pos++) {
		memset(ring, 0, sizeof ring);
		ring[2 * (100 + pos) + 1] = 0x02;
		trig_setup(&t, &s, 0xFFFF);
		CHECK(t.n == 1 && trig_scan(&t, ring, 2048, 2, 0, 2048) == 100 + pos);
	}
	/* the same sample in both stages' patterns: the second needs a later one */
	memset(ring, 0, sizeof ring);
	ring[20] = 0x03; ring[30] = 0x03;
	s.stage[0] = (struct sump_stage){ 0x01, 0x01, 0 };
	s.stage[1] = (struct sump_stage){ 0x02, 0x02, 1 << 16 | SUMP_START };
	trig_setup(&t, &s, 0xFF);
	CHECK(trig_scan(&t, ring, 4096, 1, 0, 4096) == 30);
}

/* ---- the samples back ---- */

static void test_emit(void) {
	uint8_t out[64];
	for (int i = 0; i < 4096; i++) ring[i] = (uint8_t)i;
	/* 8 channels, one group: newest first */
	struct sump_send q = { .first = 100, .count = 10, .groups = 1, .bps = 1 };
	size_t n = sump_emit(&q, ring, 4096, out, sizeof out);
	CHECK(n == 10 && out[0] == 109 && out[9] == 100);
	CHECK(sump_emit(&q, ring, 4096, out, sizeof out) == 0);
	/* in pieces, and before the start: zeros */
	q = (struct sump_send){ .first = -3, .count = 8, .groups = 1, .bps = 1 };
	CHECK(sump_emit(&q, ring, 4096, out, 5) == 5 && out[0] == 4 && out[4] == 0);
	CHECK(sump_emit(&q, ring, 4096, out, 5) == 3 && out[0] == 0 && out[2] == 0);
	/* wrapped */
	q = (struct sump_send){ .first = 4094, .count = 4, .groups = 1, .bps = 1 };
	CHECK(sump_emit(&q, ring, 4096, out, sizeof out) == 4 && out[0] == 1 && out[1] == 0 && out[2] == 0xFF && out[3] == 0xFE);
	/* 16 channels, both groups: low byte first; one group: only its byte */
	q = (struct sump_send){ .first = 0, .count = 2, .groups = 3, .bps = 2 };
	CHECK(sump_emit(&q, ring, 2048, out, sizeof out) == 4 && out[0] == 2 && out[1] == 3 && out[2] == 0 && out[3] == 1);
	q = (struct sump_send){ .first = 0, .count = 2, .groups = 2, .bps = 2 };
	CHECK(sump_emit(&q, ring, 2048, out, sizeof out) == 2 && out[0] == 3 && out[1] == 1);
	/* a whole sample or none */
	q = (struct sump_send){ .first = 0, .count = 2, .groups = 3, .bps = 2 };
	CHECK(sump_emit(&q, ring, 2048, out, 3) == 2 && q.sent == 1);
	/* inverted */
	q = (struct sump_send){ .first = 5, .count = 1, .groups = 1, .bps = 1, .invert = 1 };
	CHECK(sump_emit(&q, ring, 4096, out, sizeof out) == 1 && out[0] == (uint8_t)~5);
}

/* ---- the sample clock ---- */

static void test_timing(void) {
	struct cap_timing t;
	cap_timing(0, 100000000, &t);
	CHECK(t.cycles == 1 && !t.slow && t.div_int == 1 && t.div_frac == 0);       /* 100 MHz */
	cap_timing(99, 100000000, &t);
	CHECK(t.cycles == 100 && !t.slow && t.div_int == 100);                      /* 1 MHz */
	cap_timing(65535, 100000000, &t);
	CHECK(t.cycles == 65536 && !t.slow && t.div_int == 65536);
	/* slower: the loop; every rate sigrok offers down to 10 Hz, within 1/256 of a cycle */
	static const uint32_t rates[] = { 1000, 500, 200, 100, 50, 20, 10 };
	for (unsigned i = 0; i < sizeof rates / sizeof rates[0]; i++) {
		uint32_t div = 100000000 / rates[i] - 1;
		cap_timing(div, 100000000, &t);
		double per = (t.loop + 3) * (t.div_int + t.div_frac / 256.0);
		CHECKF(t.slow && t.div_int >= 1 && t.div_int <= 65535 && per > t.cycles - 0.6 && per < t.cycles + 0.6 + (t.loop + 3) / 256.0,
		       "%lu Hz: %u cycles, loop %u, div %u+%u/256 = %.2f", (unsigned long)rates[i], t.cycles, t.loop, t.div_int, t.div_frac, per);
	}
	cap_timing(0xFFFFFF, 100000000, &t);
	CHECK(t.slow && t.cycles == 16777216 && t.div_int <= 65535);
	/* a clk_sys of 125 MHz: 1 MHz is 125 cycles */
	cap_timing(99, 125000000, &t);
	CHECK(t.cycles == 125 && t.div_int == 125);
}

/* ---- the console ---- */

static struct vt vt;
static void out(void *ctx, const char *s) { (void)ctx; vt_feed(&vt, s); }
static int row_has(int r, const char *s) { return strstr(vt_row(&vt, r), s) != 0; }

static enum tbn_act keys(struct tbn_form *f, const char *s) {
	enum tbn_act a = TBN_ACT_NONE;
	for (; *s; s++) { enum tbn_act r = tbn_form_key(f, *s); if (r != TBN_ACT_NONE) a = r; }
	return a;
}

static void test_console(void) {
	static struct tbn_form f;
	struct cap_cfg c;
	struct cap_app app = { &c, { 0 } };
	cap_cfg_defaults(&c);
	CHECK(cap_cfg_valid(&c) && c.channels == CAP_CH8 && c.first == 12);
	cap_console_bind(&c, "1.0");
	c.ui = TBUI_FULL;
	vt_init(&vt);
	tbn_form_init(&f, &cap_tool, &app, &c.ui, &c.theme, 1, out, NULL);
	tbn_form_terminal(&f);
	CHECK(vt.bad == 0 && vt_unpainted(&vt) == 0 && vt.used256);
	CHECK(row_has(1, "TOOLBENCH") && row_has(1, "capture 1.0") && row_has(1, "Werkzeug") && row_has(1, "logic analyzer"));
	CHECK(row_has(4, "Settings") && row_has(5, "Channels") && row_has(5, " 8 ") && row_has(6, "GPIO12 (PMOD 10)"));
	CHECK(row_has(7, "pull-down") && row_has(8, "none") && row_has(5, "1 kHz") == 0);
	CHECK(row_has(12, "Capture") && row_has(13, "Ready. In PulseView") && row_has(14, "8 channels, GPIO12-19"));
	CHECK(row_has(14, "196608 samples") && row_has(15, " 0: PMOD 10") && row_has(15, " 3: PMOD 3") && row_has(16, " 7: PMOD 1"));
	CHECK(vt_count_bg(&vt, 5, 27) >= 20 && vt_at(&vt, 13, 6)->fg != 203);   /* the chosen setting; no error */

	/* 16 channels from GPIO12 would reach the LEDs: refused, with why */
	CHECK(keys(&f, "\033[C") == TBN_ACT_NONE && c.channels == CAP_CH8 && row_has(22, "No other value works"));
	CHECK(keys(&f, ":channels 16\r") == TBN_ACT_NONE && c.channels == CAP_CH8 && row_has(22, "GPIO20, the board's own"));
	/* the first pin steps over what cannot work: 13 to 29 reach a reserved pin or past 29 */
	CHECK(keys(&f, "\033[B") == TBN_ACT_NONE && f.field == 1);
	CHECK(keys(&f, "\033[C") == TBN_ACT_APPLY && c.first == 0);      /* wraps to 0 */
	CHECK(row_has(6, "GPIO0 (IO 1)") && row_has(14, "GPIO0-7"));
	CHECK(keys(&f, "\033[D") == TBN_ACT_APPLY && c.first == 12);
	/* typed */
	CHECK(keys(&f, "4\r") == TBN_ACT_APPLY && c.first == 4);
	CHECK(keys(&f, "20\r") == TBN_ACT_NONE && c.first == 4 && row_has(22, "GPIO20 is the board's own"));
	CHECK(keys(&f, ":channels 16\r") == TBN_ACT_APPLY && c.channels == CAP_CH16 && row_has(14, "16 channels, GPIO4-19"));
	CHECK(row_has(14, "98304 samples") && row_has(18, "12: PMOD 8") && row_has(18, "15: PMOD 1"));
	CHECK(keys(&f, ":first gpio5\r") == TBN_ACT_NONE && c.first == 4);         /* 5 + 15 = 20 */
	CHECK(keys(&f, ":pull up\r") == TBN_ACT_APPLY && c.pull == CAP_PULL_UP && row_has(7, "pull-up"));
	CHECK(keys(&f, ":pull sideways\r") == TBN_ACT_NONE && row_has(22, "pull: none down up"));
	/* the test signal: on a channel, no wire */
	CHECK(keys(&f, ":test gp6\r") == TBN_ACT_APPLY && c.test == 6 && row_has(19, "channel 2 (no wire needed)"));
	CHECK(keys(&f, ":testspeed 1m\r") == TBN_ACT_APPLY && c.test_speed == CAP_TEST_1M && row_has(19, "1 MHz on GPIO6"));
	CHECK(keys(&f, ":test 21\r") == TBN_ACT_NONE && c.test == 6);
	CHECK(keys(&f, ":test none\r") == TBN_ACT_APPLY && c.test == -1);
	CHECK(keys(&f, ":first\r") == TBN_ACT_NONE && row_has(22, "First pin: GPIO4 (IO 5)"));
	CHECK(keys(&f, ":frobnicate\r") == TBN_ACT_NONE && row_has(22, "unknown command"));
	CHECK(vt.bad == 0 && vt_unpainted(&vt) == 0);

	/* the status as the capture goes */
	app.st = (struct cap_status){ CAP_WAITING, 8192, 4096, 1000000, 2, 1, -1, 0, 0 };
	tbn_form_status(&f);
	CHECK(row_has(13, "Waiting for the trigger (stage 2 of 2), sampling at 1 MHz"));
	app.st = (struct cap_status){ CAP_DONE, 8192, 4096, 2500000, 1, 1, 4096, 123, 1 };
	tbn_form_status(&f);
	CHECK(row_has(13, "Captured 8192 samples at 2.50 MHz; the trigger at sample 4096"));
	CHECK(row_has(14, "123 samples were overwritten"));

	/* keys: S, R, D, T, B after a moment; help */
	CHECK(keys(&f, "s") == TBN_ACT_NONE && tbn_form_tick(&f, 200) == TBN_ACT_SAVE);
	CHECK(keys(&f, "r") == TBN_ACT_NONE && tbn_form_tick(&f, 200) == TBN_ACT_LOAD);
	CHECK(keys(&f, "d") == TBN_ACT_NONE && tbn_form_tick(&f, 200) == TBN_ACT_DEFAULTS);
	CHECK(keys(&f, "t") == TBN_ACT_NONE && tbn_form_tick(&f, 200) == TBN_ACT_TOOLBELT);
	CHECK(keys(&f, "b") == TBN_ACT_NONE && tbn_form_tick(&f, 200) == TBN_ACT_BOOTLOADER);
	CHECK(keys(&f, "?") == TBN_ACT_NONE && tbn_form_tick(&f, 200) == TBN_ACT_NONE && f.page && row_has(3, "Keys and commands"));
	CHECK(row_has(4, "logic analyzer for PulseView"));
	int found = 0;
	for (int r = 4; r <= 22; r++) if (row_has(r, "testspeed    1k|10k|100k|1m")) found = 1;
	CHECK(!found);                  /* below: scroll */
	for (int i = 0; i < 10; i++) keys(&f, "\033[B");
	for (int r = 4; r <= 22; r++) if (row_has(r, "testspeed    1k|10k|100k|1m")) found = 1;
	CHECK(found);
	CHECK(keys(&f, "x") == TBN_ACT_NONE && !f.page && row_has(4, "Settings"));
	CHECK(vt.bad == 0 && vt_unpainted(&vt) == 0);

	/* basic: 16 colours, ASCII lines */
	c.ui = TBUI_BASIC;
	vt_init(&vt);
	tbn_form_init(&f, &cap_tool, &app, &c.ui, &c.theme, 0, out, NULL);
	tbn_form_terminal(&f);
	CHECK(vt.bad == 0 && !vt.used256 && !vt.used_utf8 && row_has(4, "+- Settings") && vt_unpainted(&vt) == 0);
	CHECK(keys(&f, ":toolbelt\r") == TBN_ACT_NONE && row_has(22, "Toolbelt is not on this board"));

	/* plain: lines */
	c.ui = TBUI_PLAIN;
	vt_init(&vt);
	tbn_form_init(&f, &cap_tool, &app, &c.ui, &c.theme, 1, out, NULL);
	tbn_form_terminal(&f);
	CHECK(!vt.esc_seen);
	int seen = 0;
	for (int r = 1; r <= 24; r++) if (row_has(r, "Toolbench capture 1.0 on Werkzeug")) seen = 1;
	CHECK(seen);
	seen = 0;
	for (int r = 1; r <= 24; r++) if (row_has(r, "Channels       16") && row_has(r, "(channels 16)")) seen = 1;
	CHECK(seen);
	CHECK(keys(&f, "channels 8\r") == TBN_ACT_APPLY && c.channels == CAP_CH8);
	CHECK(keys(&f, "save\r") == TBN_ACT_SAVE);
	CHECK(!vt.esc_seen);

	/* auto: the terminal answers, the full screen */
	c.ui = TBUI_AUTO;
	vt_init(&vt);
	tbn_form_init(&f, &cap_tool, &app, &c.ui, &c.theme, 1, out, NULL);
	tbn_form_terminal(&f);
	tbn_form_tick(&f, 300);
	keys(&f, "\033[24;80R\033[>1;10;0c");
	tbn_form_tick(&f, 600);
	CHECK(f.t.ui == TBUI_FULL && row_has(4, "Settings"));
}

int main(void) {
	test_sump();
	test_trigger();
	test_emit();
	test_timing();
	test_console();
	printf("capture tests: %d checks, %d failed\n", checks, failed);
	return failed ? 1 : 0;
}
