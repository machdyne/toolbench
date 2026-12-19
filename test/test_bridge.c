/*
 * Toolbench bridge: host tests. The settings, the checks, which engine runs
 * a port, PIO frames, the commands, and the console on a model terminal
 * (Toolbelt's test/vt.h). No board, no SDK: make -C test
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "bridge.h"
#include "menu.h"
#include "vt.h"

static int checks, fails;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
#define CHECKF(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s: ", __FILE__, __LINE__, #c); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* the boards, as the firmware has them */
extern const struct br_board br_board;          /* board_werkzeug.c, linked in */
static const struct br_board *wz = &br_board;

static struct br_board plain_board(void) {
	struct br_board b = { .name = "Test", .reserved = 1u << 25, .labels = NULL };
	for (int i = 0; i < BR_PORTS; i++)
		b.defaults[i] = (struct br_port){ .on = 0, .tx = BR_NONE, .rx = BR_NONE, .rts = BR_NONE, .cts = BR_NONE,
		                                  .dtr = BR_NONE, .bits = 8, .stop = 1, .follow = 1, .baud = 115200 };
	return b;
}

static void test_pins(void) {
	/* the hardware UARTs' pins, from the RP2040 datasheet's function table */
	int tx0[] = { 0, 12, 16, 28 }, rx0[] = { 1, 13, 17, 29 }, tx1[] = { 4, 8, 20, 24 }, rx1[] = { 5, 9, 21, 25 };
	int cts0[] = { 2, 14, 18 }, rts0[] = { 3, 15, 19 }, cts1[] = { 6, 10, 22, 26 }, rts1[] = { 7, 11, 23, 27 };
	for (int i = 0; i < 4; i++) {
		CHECK(br_hw_pin(0, tx0[i], 't') && !br_hw_pin(1, tx0[i], 't') && !br_hw_pin(0, tx0[i], 'r'));
		CHECK(br_hw_pin(0, rx0[i], 'r') && br_hw_pin(1, tx1[i], 't') && br_hw_pin(1, rx1[i], 'r'));
		CHECK(br_hw_pin(1, cts1[i], 'C') && br_hw_pin(1, rts1[i], 'R'));
	}
	for (int i = 0; i < 3; i++) CHECK(br_hw_pin(0, cts0[i], 'C') && br_hw_pin(0, rts0[i], 'R'));
	int n = 0;
	for (int g = -1; g <= 31; g++) for (int u = 0; u < 2; u++) n += br_hw_pin(u, g, 't');
	CHECK(n == 8);
}

static void test_plan(void) {
	struct br_cfg c;
	struct br_plan p[BR_PORTS];
	/* the Werkzeug: port 1 on the PMOD's Pmod Type 3 pins, in PIO */
	br_defaults(&c, wz);
	CHECK(br_valid(&c) && c.port[0].on && c.port[0].tx == 17 && c.port[0].rx == 15);
	CHECK(c.port[0].rts == 13 && c.port[0].cts == 19 && c.port[0].baud == 115200 && c.port[0].follow);
	br_plan(&c, wz, p);
	CHECK(p[0].engine == BR_ENG_PIO && p[0].pio == 0 && p[0].sm_tx == 0 && p[0].sm_rx == 1);
	CHECK(p[1].engine == BR_ENG_OFF && !p[1].why);
	/* all four on: IO 1/2 on UART0, IO 5/6 on UART1, the bottom PMOD row in PIO */
	for (int i = 0; i < BR_PORTS; i++) c.port[i].on = 1;
	br_plan(&c, wz, p);
	CHECK(p[1].engine == BR_ENG_UART0 && p[2].engine == BR_ENG_UART1);
	CHECK(p[3].engine == BR_ENG_PIO && p[3].pio == 0 && p[3].sm_tx == 2 && p[3].sm_rx == 3);
	for (int i = 0; i < BR_PORTS; i++) CHECKF(!br_check(&c, wz, i), "port %d: %s", i + 1, br_check(&c, wz, i));
	/* four PIO UARTs: both PIO blocks */
	struct br_board b = plain_board();
	br_defaults(&c, &b);
	int pins[4][2] = { { 2, 3 }, { 6, 7 }, { 10, 11 }, { 14, 15 } };     /* no UART's TX/RX */
	for (int i = 0; i < 4; i++) { c.port[i].on = 1; c.port[i].tx = (int8_t)pins[i][0]; c.port[i].rx = (int8_t)pins[i][1]; }
	br_plan(&c, &b, p);
	CHECK(p[0].pio == 0 && p[1].pio == 0 && p[2].pio == 1 && p[3].pio == 1);
	CHECK(p[3].sm_tx == 2 && p[3].sm_rx == 3);
	/* a hardware UART goes to the first port that can use it */
	c.port[0].tx = 0; c.port[0].rx = 1;
	c.port[1].tx = 12; c.port[1].rx = 13;          /* UART0 too: taken, so PIO */
	br_plan(&c, &b, p);
	CHECK(p[0].engine == BR_ENG_UART0 && p[1].engine == BR_ENG_PIO);
	/* transmit or receive only: one state machine */
	c.port[1].tx = BR_NONE;
	br_plan(&c, &b, p);
	CHECK(p[1].engine == BR_ENG_PIO && p[1].sm_tx < 0 && p[1].sm_rx == 0);
	/* hardware flow control only on the UART's own CTS/RTS pins */
	c.port[0].flow = BR_FLOW_RTSCTS; c.port[0].cts = 2; c.port[0].rts = 3;
	br_plan(&c, &b, p);
	CHECK(p[0].engine == BR_ENG_UART0 && p[0].hw_flow);
	c.port[0].rts = 19 + 1;                         /* GPIO20: not UART0's RTS */
	br_plan(&c, &b, p);
	CHECK(p[0].engine == BR_ENG_UART0 && !p[0].hw_flow);
}

static void test_check(void) {
	struct br_cfg c;
	struct br_plan p[BR_PORTS];
	br_defaults(&c, wz);
	c.port[1].on = 1;
	c.port[1].tx = 17;                              /* port 1's TX */
	const char *why = br_check(&c, wz, 1);
	CHECKF(why && strstr(why, "GPIO17 is port 1's TX"), "%s", why);
	CHECK(!br_check(&c, wz, 0));                    /* the first keeps it */
	br_plan(&c, wz, p);
	CHECK(p[0].engine == BR_ENG_PIO && p[1].engine == BR_ENG_OFF && p[1].why);
	c.port[1].tx = 20;                              /* the green LED */
	CHECK((why = br_check(&c, wz, 1)) && strstr(why, "board's own"));
	c.port[1].tx = 1;                               /* its own RX too */
	CHECK((why = br_check(&c, wz, 1)) && strstr(why, "both TX and RX"));
	c.port[1].tx = BR_NONE; c.port[1].rx = BR_NONE;
	CHECK((why = br_check(&c, wz, 1)) && strstr(why, "no TX or RX"));
	c.port[1].tx = 0; c.port[1].rx = 1; c.port[1].baud = 100;
	CHECK((why = br_check(&c, wz, 1)) && strstr(why, "speed"));
	c.port[1].baud = 9600; c.port[1].flow = BR_FLOW_RTSCTS;
	CHECK((why = br_check(&c, wz, 1)) && strstr(why, "RTS or CTS"));
	c.port[1].flow = BR_FLOW_NONE; c.port[1].tx = 30;
	CHECK((why = br_check(&c, wz, 1)) && strstr(why, "no GPIO30"));
	c.port[1].on = 0;
	CHECK(!br_check(&c, wz, 1));                    /* off: anything goes */
}

static void test_frames(void) {
	struct br_port p = { .bits = 8, .parity = BR_PAR_NONE, .stop = 1 };
	/* 8N1, 0x55: start 0, 1 0 1 0 1 0 1 0, stop 1 */
	uint32_t w = br_frame_tx(&p, 0x55);
	CHECK((w & 31) == 9 && (w >> 5) == (0x55u << 1 | 1u << 9));
	CHECK(br_frame_bits(&p) == 10 && br_frame_rx_bits(&p) == 8);
	/* the receiver's word: the bits it shifted in, at the top */
	int fmts[][3] = { { 8, 0, 1 }, { 7, 2, 1 }, { 8, 1, 2 }, { 5, 0, 1 }, { 6, 2, 2 }, { 8, 2, 1 } };
	for (unsigned f = 0; f < sizeof fmts / sizeof fmts[0]; f++) {
		p.bits = (uint8_t)fmts[f][0]; p.parity = (uint8_t)fmts[f][1]; p.stop = (uint8_t)fmts[f][2];
		int bad = 0;
		for (int d = 0; d < 256; d++) {
			uint32_t tx = br_frame_tx(&p, (uint8_t)d);
			int n = (int)(tx & 31) + 1;
			uint32_t frame = tx >> 5;
			bad += n != br_frame_bits(&p) || (frame & 1) || !(frame >> (n - 1) & 1);
			/* what the receiver sees: data and parity, after the start bit */
			int rn = br_frame_rx_bits(&p);
			uint32_t got = ((frame >> 1) & ((1u << rn) - 1)) << (32 - rn);
			bad += br_frame_rx(&p, got) != (d & ((1 << p.bits) - 1));
			if (p.parity) bad += br_frame_rx(&p, got ^ (1u << (32 - rn))) != -2;    /* a bit flipped */
		}
		CHECKF(!bad, "format %d%c%d: %d", fmts[f][0], "NOE"[fmts[f][1]], fmts[f][2], bad);
	}
	/* even parity of 0x01 is 1; odd parity of 0x01 is 0 */
	p.bits = 8; p.stop = 1; p.parity = BR_PAR_EVEN;
	CHECK((br_frame_tx(&p, 1) >> 5 >> 9 & 1) == 1);
	p.parity = BR_PAR_ODD;
	CHECK((br_frame_tx(&p, 1) >> 5 >> 9 & 1) == 0);
	CHECK(br_frame_rx(&p, 0xFFFFFFFFu) == -1);
}

static void test_commands(void) {
	struct br_cfg c;
	char err[100], s[128];
	int ch;
	br_defaults(&c, wz);
	strcpy(s, "2 on tx 0 rx gpio1 baud 9600 format 7E2 flow rtscts cts 2 rts GP3 follow off dtr 6");
	CHECKF(br_command_port(&c, wz, s, &ch, err, sizeof err) == 1, "%s", err);
	struct br_port *p = &c.port[1];
	CHECK(ch == 1 && p->on && p->tx == 0 && p->rx == 1 && p->baud == 9600 && p->bits == 7);
	CHECK(p->parity == BR_PAR_EVEN && p->stop == 2 && p->flow && p->cts == 2 && p->rts == 3 && !p->follow && p->dtr == 6);
	strcpy(s, "2 off dtr -");
	CHECK(br_command_port(&c, wz, s, &ch, err, sizeof err) == 1 && !p->on && p->dtr == BR_NONE);
	const char *bad[] = { "5 on", "x", "", "1 tx 30", "1 baud 10", "1 format 9N1", "1 flow x", "1 bogus 1", "1 tx" };
	for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; i++) {
		struct br_cfg before = c;
		strcpy(s, bad[i]);
		CHECKF(br_command_port(&c, wz, s, &ch, err, sizeof err) == -1 && err[0], "%s", bad[i]);
		CHECKF(!memcmp(&before, &c, sizeof c), "%s changed it", bad[i]);
	}
	br_format(&c.port[0], s, sizeof s);
	CHECK(!strcmp(s, "8N1"));
	br_pin_name(wz, 17, s, sizeof s);
	CHECK(!strcmp(s, "GPIO17 (PMOD 2)"));
	br_pin_name(wz, BR_NONE, s, sizeof s);
	CHECK(!strcmp(s, "-"));
}

/* ---- the console ---- */

static struct vt vt;
static char outbuf[65536];
static void out(void *ctx, const char *s) {
	(void)ctx;
	vt_feed(&vt, s);
	if (strlen(outbuf) + strlen(s) < sizeof outbuf) strcat(outbuf, s);
}
static int row_has(int r, const char *s) { return strstr(vt_row(&vt, r), s) != 0; }

static enum br_act keys(struct br_menu *m, const char *s) {
	enum br_act a = BR_ACT_NONE;
	for (; *s; s++) { enum br_act r = br_menu_key(m, *s); if (r != BR_ACT_NONE) a = r; }
	return a;
}
static enum br_act keys_t(struct br_menu *m, const char *s, uint32_t ms) {
	enum br_act a = keys(m, s);
	enum br_act r = br_menu_tick(m, ms);
	return r != BR_ACT_NONE ? r : a;
}

static void open_menu(struct br_menu *m, struct br_cfg *c, struct br_stats *st, int ui) {
	vt_init(&vt);
	outbuf[0] = 0;
	br_defaults(c, wz);
	c->ui = (uint8_t)ui;
	br_menu_init(m, c, wz, st, "1.0", 1, out, NULL);
	br_menu_terminal(m);
}

static void test_console(void) {
	struct br_menu m;
	struct br_cfg c;
	struct br_stats st[BR_PORTS] = { { 1234, 56789, 0 } };

	open_menu(&m, &c, st, TBUI_FULL);
	CHECK(vt.bad == 0 && vt_unpainted(&vt) == 0 && vt.used256 && vt.used_utf8);
	CHECK(row_has(1, "TOOLBENCH") && row_has(1, "bridge 1.0") && row_has(1, "Werkzeug"));
	CHECK(row_has(4, "UART ports") && row_has(5, "State TX  RX  RTS CTS DTR   Speed"));
	CHECKF(row_has(6, " 1  ACM1  on    17  15  13  19  -    115200  8N1  none   PIO0  1234/55K"), "%s", vt_row(&vt, 6));
	CHECK(vt_count_bg(&vt, 6, 27) == 74);                   /* the chosen port, midnight's blue */
	CHECK(row_has(7, " 2  ACM2  off   0   1 ") && vt_at(&vt, 7, 10)->fg == 240);
	CHECK(row_has(11, "Port 1 (ACM1)") && row_has(13, "TX pin") && row_has(13, "GPIO17 (PMOD 2)"));
	CHECK(row_has(12, "On") && row_has(12, "yes") && row_has(12, "Speed") && row_has(12, "115200"));
	CHECK(row_has(17, "Settings") && row_has(17, "from the computer"));
	CHECK(row_has(18, "Runs on PIO0") && row_has(24, "Enter") && row_has(24, "settings"));

	/* choose port 2, turn it on: UART0 */
	CHECK(keys(&m, "\033[B") == BR_ACT_NONE && m.port == 1 && vt_count_bg(&vt, 7, 27) == 74);
	CHECK(row_has(11, "Port 2 (ACM2)") && row_has(13, "GPIO0 (IO 1)"));
	CHECK(keys(&m, " ") == BR_ACT_APPLY && m.changed == 1 && c.port[1].on && m.plan[1].engine == BR_ENG_UART0);
	CHECK(row_has(7, "on") && row_has(7, "UART0") && row_has(18, "Runs on UART0"));
	/* its settings: Down to the speed, Right: the next speed */
	CHECK(keys(&m, "\r") == BR_ACT_NONE && m.focus == 1 && m.field == 0 && row_has(24, "change"));
	for (int i = 0; i < 6; i++) keys(&m, "\033[B");
	CHECK(m.field == 6 && keys(&m, "\033[C") == BR_ACT_APPLY && c.port[1].baud == 230400);
	CHECK(keys(&m, "\033[D\033[D") == BR_ACT_APPLY && c.port[1].baud == 57600);
	/* a typed speed */
	CHECK(keys(&m, "31250") == BR_ACT_NONE && row_has(12, "31250_"));
	CHECK(keys(&m, "\r") == BR_ACT_APPLY && c.port[1].baud == 31250);
	CHECK(keys(&m, "99\r") == BR_ACT_NONE && c.port[1].baud == 31250 && row_has(22, "speed"));
	/* parity, flow, follow */
	keys(&m, "\033[B\033[B");                       /* parity */
	CHECK(m.field == 8 && keys(&m, "\033[C") == BR_ACT_APPLY && c.port[1].parity == BR_PAR_ODD);
	CHECK(row_has(14, "Parity") && row_has(14, "odd") && row_has(7, "8O1"));
	keys(&m, "\033[B\033[B\033[B ");                /* settings: fixed */
	CHECK(m.field == 11 && !c.port[1].follow && row_has(17, "fixed here"));
	/* a pin that port 1 has: an error, port 1 keeps running */
	keys(&m, "\033[B\033[B");                       /* TX pin */
	CHECK(m.field == 1 && keys(&m, "17\r") == BR_ACT_APPLY && c.port[1].tx == 17);
	CHECK(m.plan[1].engine == BR_ENG_OFF && m.plan[0].engine == BR_ENG_PIO);
	CHECK(row_has(7, "error") && row_has(18, "Cannot run: GPIO17 is port 1's TX") && vt_at(&vt, 18, 6)->fg == 203);
	CHECK(keys(&m, "0\r") == BR_ACT_APPLY && m.plan[1].engine == BR_ENG_UART0);
	/* a pin that is the board's own is skipped by Left/Right */
	c.port[1].tx = 19;
	CHECK(keys(&m, "\033[C") == BR_ACT_APPLY && c.port[1].tx == 26);
	keys(&m, "0\r");
	/* Esc: the ports again */
	CHECK(keys_t(&m, "\033", 40) == BR_ACT_NONE && m.focus == 0 && row_has(24, "on/off"));
	/* hotkeys alone; the same letters in a burst are a command */
	CHECK(keys_t(&m, "s", 50) == BR_ACT_NONE && keys_t(&m, "", 100) == BR_ACT_SAVE);
	CHECK(keys_t(&m, "r", 200) == BR_ACT_LOAD);
	CHECK(keys_t(&m, "t", 200) == BR_ACT_TOOLBELT);
	CHECK(keys(&m, "port 3 on baud 9600\r") == BR_ACT_APPLY && m.changed == 2 && c.port[2].on && c.port[2].baud == 9600);
	CHECK(m.plan[2].engine == BR_ENG_UART1 && row_has(8, "UART1") && m.port == 2);
	CHECK(keys(&m, ":port 3 format 8X1\r") == BR_ACT_NONE && row_has(22, "format 8X1") && vt_at(&vt, 22, 4)->fg == 203);
	CHECK(keys(&m, "xyzzy\r") == BR_ACT_NONE && row_has(22, "unknown command"));
	/* help: a page until a key */
	CHECK(keys_t(&m, "?", 200) == BR_ACT_NONE && m.page && row_has(3, "Keys") && row_has(4, "The ports"));
	CHECK(keys(&m, "x") == BR_ACT_NONE && !m.page && row_has(4, "UART ports"));
	/* the byte counts, redrawn when they change */
	st[0].in = 2048000;
	br_menu_tick(&m, 600);
	CHECK(row_has(6, "2000K/55K"));
	CHECK(vt.bad == 0 && vt_unpainted(&vt) == 0);

	/* basic: 16 colours, ASCII lines */
	open_menu(&m, &c, st, TBUI_BASIC);
	CHECK(vt.bad == 0 && !vt.used256 && !vt.used_utf8 && row_has(4, "+- UART ports") && vt_unpainted(&vt) == 0);

	/* auto: asks; minicom's answer is basic */
	open_menu(&m, &c, st, TBUI_AUTO);
	CHECK(!row_has(4, "UART"));
	br_menu_tick(&m, TBUI_SETTLE_MS);
	CHECK(vt.asked == 4);
	keys(&m, "\033[1;1R\033[1;2R\033[?1;2c");
	CHECK(m.t.ui == TBUI_BASIC && row_has(4, "UART ports"));

	/* plain: lines in, lines out, no escape sequences */
	open_menu(&m, &c, st, TBUI_PLAIN);
	CHECK(!vt.esc_seen && strstr(outbuf, "Toolbench bridge 1.0 on Werkzeug"));
	CHECK(strstr(outbuf, "port 1 (ACM1) on: tx GPIO17 (PMOD 2), rx GPIO15 (PMOD 3)"));
	CHECK(strstr(outbuf, "port 2 (ACM2) off") && strstr(outbuf, "on PIO0"));
	outbuf[0] = 0;
	CHECK(keys(&m, "port 2 on\r") == BR_ACT_APPLY && c.port[1].on);
	CHECK(keys(&m, "show\r") == BR_ACT_NONE && strstr(outbuf, "port 2 (ACM2) on") && strstr(outbuf, "on UART0"));
	CHECK(keys(&m, "port 9\r") == BR_ACT_NONE && strstr(outbuf, "no port 9"));
	CHECK(keys(&m, "help\r") == BR_ACT_NONE && strstr(outbuf, "port N baud B format F"));
	CHECK(keys(&m, "save\r\n") == BR_ACT_SAVE);
	vt_init(&vt);                                   /* (plain text scrolled past the model's 24 rows) */
	CHECK(keys(&m, "ui full\r") == BR_ACT_NONE && m.t.ui == TBUI_FULL && c.ui == TBUI_FULL && vt.esc_seen);
	CHECK(row_has(4, "UART ports"));
	CHECK(keys(&m, ":theme fawn\r") == BR_ACT_NONE && c.theme == TBUI_FAWN && vt_at(&vt, 3, 40)->bg == 181);
	CHECKF(vt.bad == 0, "%d", vt.bad);
}

int main(void) {
	test_pins();
	test_plan();
	test_check();
	test_frames();
	test_commands();
	test_console();
	printf("bridge tests: %d checks, %d failed\n", checks, fails);
	return fails != 0;
}
