/*
 * Toolbench probe: host tests (make -C test): CMSIS-DAP as OpenOCD and
 * probe-rs speak it, against an SWD target modelled here at the level of
 * transfers (a DP, and a MEM-AP with RAM and the CPUID), and the console.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "probe.h"
#include "vt.h"

static int checks, failed;
#define CHECK(c) do { checks++; if (!(c)) { failed++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

/* ---- an SWD target ---- */

#define RAM 0x20000000u
static uint32_t ram[4096];
static struct {
	uint32_t ctrl, select, ap_last, csw, tar, abort;
	int waits, fault_next, transfers;
	uint8_t seq[64]; int nseq;
	uint8_t pins_out, pins_sel;
	uint32_t hz;
	int trn, dp, idle, connected;
} t;

static uint32_t mem_read(uint32_t a) {
	if (a == 0xE000ED00) return 0x410CC601;                 /* CPUID: Cortex-M0+ */
	if (a >= RAM && a < RAM + sizeof ram) return ram[(a - RAM) / 4];
	return 0;
}
static void mem_write(uint32_t a, uint32_t v) { if (a >= RAM && a < RAM + sizeof ram) ram[(a - RAM) / 4] = v; }

static uint32_t ap_reg(uint32_t addr) {
	switch (addr) {
	case 0x00: return t.csw;
	case 0x04: return t.tar;
	case 0x0C: { uint32_t v = mem_read(t.tar); if ((t.csw >> 4 & 3) == 1) t.tar += 4; return v; }
	case 0xFC: return 0x04770031;                          /* IDR: AHB-AP */
	default: return 0;
	}
}

static int transfer(void *ctx, uint8_t req, uint32_t *data) {
	(void)ctx;
	t.transfers++;
	if (t.waits > 0) { t.waits--; return DAP_ACK_WAIT; }
	if (t.fault_next) { t.fault_next = 0; return DAP_ACK_FAULT; }
	int ap = req & 1, rnw = req >> 1 & 1;
	uint32_t a = req & 0xC;
	if (!ap) {
		if (rnw) {
			switch (a) {
			case 0x0: *data = 0x0BC11477; break;
			case 0x4: *data = t.ctrl | (t.ctrl & 0x50000000) << 1; break;
			case 0x8: *data = 0; break;
			case 0xC: *data = t.ap_last; break;
			}
		} else {
			switch (a) {
			case 0x0: t.abort = *data; break;
			case 0x4: t.ctrl = *data; break;
			case 0x8: t.select = *data; break;
			}
		}
		return DAP_ACK_OK;
	}
	uint32_t addr = (t.select & 0xF0) | a;
	if (rnw) {
		*data = t.ap_last;                      /* posted: the read before */
		t.ap_last = ap_reg(addr);
	} else {
		if (addr == 0x00) t.csw = *data;
		else if (addr == 0x04) t.tar = *data;
		else if (addr == 0x0C) { mem_write(t.tar, *data); if ((t.csw >> 4 & 3) == 1) t.tar += 4; }
	}
	return DAP_ACK_OK;
}
static void seq_out(void *ctx, const uint8_t *b, int n) { (void)ctx; memcpy(t.seq, b, (size_t)(n + 7) / 8); t.nseq = n; }
static void seq_in(void *ctx, uint8_t *b, int n) { (void)ctx; for (int i = 0; i < (n + 7) / 8; i++) b[i] = (uint8_t)(0xA5 ^ i); }
static uint32_t clk(void *ctx, uint32_t hz) { (void)ctx; t.hz = hz > 31250000 ? 31250000 : hz; return t.hz; }
static void config(void *ctx, int trn, int dp, int idle) { (void)ctx; t.trn = trn; t.dp = dp; t.idle = idle; }
static uint8_t pins(void *ctx, uint8_t out, uint8_t sel, uint32_t w) { (void)ctx; (void)w; t.pins_out = out; t.pins_sel = sel; return (uint8_t)((out & sel) | 0x80); }
static void delay(void *ctx, uint32_t us) { (void)ctx; (void)us; }
static void connect(void *ctx, int on) { (void)ctx; t.connected = on; }
static const struct dap_io io = { NULL, transfer, seq_out, seq_in, clk, config, pins, delay, connect, NULL };

/* ---- the host's side ---- */

static struct dap d;
static uint8_t r[DAP_PACKET];
static int rn;

static int cmd(const uint8_t *b, int n) {
	CHECK(dap_length(b, n) == n);
	rn = dap_command(&d, b, n, r);
	return rn;
}
#define CMD(...) do { static const uint8_t b_[] = { __VA_ARGS__ }; cmd(b_, (int)sizeof b_); } while (0)
static uint32_t word(int at) { return (uint32_t)r[at] | (uint32_t)r[at + 1] << 8 | (uint32_t)r[at + 2] << 16 | (uint32_t)r[at + 3] << 24; }
#define W(v) (uint8_t)(v), (uint8_t)((v) >> 8), (uint8_t)((v) >> 16), (uint8_t)((uint32_t)(v) >> 24)

static void test_dap(void) {
	dap_init(&d, &io, "E66138935F2A4D2F", "Toolbench probe CMSIS-DAP", "1.0");

	/* the lengths of commands, from their bytes (several in a stream) */
	static const uint8_t two[] = { 0x00, 0x02, 0x05, 0, 2, 0x02, 0x01, W(5) };
	CHECK(dap_length(two, 11) == 2 && dap_length(two + 2, 9) == 9 && dap_length(two + 2, 8) == 0);
	static const uint8_t blk[] = { 0x06, 0, 2, 0, 0x0D, W(1), W(2) };
	CHECK(dap_length(blk, 13) == 13 && dap_length(blk, 12) == 0);
	static const uint8_t seq[] = { 0x1D, 2, 8, 0xFF, 0x80 | 4 };
	CHECK(dap_length(seq, 5) == 5);
	static const uint8_t ex[] = { 0x7E, 2, 0x11, W(1000000), 0x00, 0x04 };
	CHECK(dap_length(ex, 9) == 9);
	CHECK(dap_length((const uint8_t *)"\x12\x00", 2) == 0);          /* 256 bits: 32 bytes to come */

	/* Info, as probe-rs and OpenOCD ask */
	CMD(0x00, 0x01); CHECK(rn == 2 + 9 && r[1] == 9 && !strcmp((char *)r + 2, "Machdyne"));
	CMD(0x00, 0x02); CHECK(!strcmp((char *)r + 2, "Toolbench probe CMSIS-DAP"));
	CMD(0x00, 0x03); CHECK(!strcmp((char *)r + 2, "E66138935F2A4D2F"));
	CMD(0x00, 0x04); CHECK(!strcmp((char *)r + 2, "2.1.0"));
	CMD(0x00, 0x09); CHECK(!strcmp((char *)r + 2, "1.0"));
	CMD(0x00, 0xF0); CHECK(rn == 3 && r[1] == 1 && r[2] == 0x01);    /* SWD */
	CMD(0x00, 0xFE); CHECK(rn == 3 && r[2] == 4);
	CMD(0x00, 0xFF); CHECK(rn == 4 && r[2] == 64 && r[3] == 0);
	CMD(0x00, 0x06); CHECK(rn == 2 && r[1] == 0);

	CMD(0x02, 0x00); CHECK(rn == 2 && r[1] == 1 && t.connected && d.st.connected);
	CMD(0x02, 0x02); CHECK(r[1] == 0);                               /* JTAG: no */
	CMD(0x11, W(4000000)); CHECK(rn == 2 && r[1] == 0 && d.st.hz == 4000000);
	CMD(0x04, 2, 100, 0, 0, 0);    /* idle 2, wait retry 100, match retry 0 */
	CHECK(r[0] == 0x04 && t.idle == 2 && d.wait_retry == 100);
	CMD(0x13, 0x00); CHECK(t.trn == 1 && t.dp == 0);

	/* the line reset and JTAG-to-SWD, as sequences */
	CMD(0x12, 51, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x07); CHECK(rn == 2 && t.nseq == 51);
	CMD(0x12, 16, 0x9E, 0xE7); CHECK(t.nseq == 16 && t.seq[0] == 0x9E && t.seq[1] == 0xE7);
	/* DPIDR */
	CMD(0x05, 0, 1, 0x02); CHECK(rn == 7 && r[1] == 1 && r[2] == 1 && word(3) == 0x0BC11477 && d.st.dpidr == 0x0BC11477);
	/* power up, and see it */
	CMD(0x05, 0, 2, 0x04, W(0x50000000), 0x06);
	CHECK(rn == 7 && r[1] == 2 && r[2] == 1 && word(3) == 0xF0000000);
	/* the AP's IDR: bank 0xF; a posted read, finished by RDBUFF */
	CMD(0x05, 0, 2, 0x08, W(0xF0), 0x0F);
	CHECK(rn == 7 && r[1] == 2 && word(3) == 0x04770031);
	/* the CPUID through the MEM-AP */
	CMD(0x05, 0, 4, 0x08, W(0), 0x01, W(0x23000012), 0x05, W(0xE000ED00), 0x0F);
	CHECK(rn == 7 && r[1] == 4 && r[2] == 1 && word(3) == 0x410CC601);
	/* three AP reads in a row: each the one before's data, the last by RDBUFF */
	for (int i = 0; i < 4; i++) ram[i] = 0x11111111u * (uint32_t)(i + 1);
	CMD(0x05, 0, 4, 0x05, W(RAM), 0x0F, 0x0F, 0x0F);
	CHECK(rn == 3 + 12 && r[1] == 4 && word(3) == 0x11111111 && word(7) == 0x22222222 && word(11) == 0x33333333);
	/* a DP read after an AP read: the AP's data first */
	CMD(0x05, 0, 3, 0x05, W(RAM + 12), 0x0F, 0x02);
	CHECK(rn == 3 + 8 && word(3) == 0x44444444 && word(7) == 0x0BC11477);
	/* a block: write 12 words, read them back */
	uint8_t b[5 + 48] = { 0x06, 0, 12, 0, 0x0D };
	for (int i = 0; i < 12; i++) { uint32_t v = 0xC0DE0000u + (uint32_t)i; memcpy(b + 5 + 4 * i, &v, 4); }
	CMD(0x05, 0, 1, 0x05, W(RAM + 0x100));
	cmd(b, sizeof b);
	CHECK(rn == 4 && r[1] == 12 && r[2] == 0 && r[3] == 1 && ram[0x40] == 0xC0DE0000 && ram[0x4B] == 0xC0DE000B);
	CMD(0x05, 0, 1, 0x05, W(RAM + 0x100));
	CMD(0x06, 0, 12, 0, 0x0F);
	int same = rn == 4 + 48 && r[1] == 12 && r[3] == 1;
	for (int i = 0; same && i < 12; i++) same = word(4 + 4 * i) == 0xC0DE0000u + (uint32_t)i;
	CHECK(same);
	/* as many as fit in a packet: 15 words */
	CMD(0x06, 0, 40, 0, 0x0F);
	CHECK(rn == 4 + 60 && r[1] == 15);
	/* WAIT: retried; too many: the transfer stops there */
	t.waits = 3;
	CMD(0x05, 0, 1, 0x02);
	CHECK(r[1] == 1 && r[2] == 1 && word(3) == 0x0BC11477 && d.st.waits >= 3);
	t.waits = 1000;
	CMD(0x05, 0, 2, 0x02, 0x02);
	CHECK(rn == 3 && r[1] == 0 && r[2] == DAP_ACK_WAIT);
	t.waits = 0;
	/* FAULT */
	t.fault_next = 1;
	CMD(0x05, 0, 2, 0x02, 0x02);
	CHECK(rn == 3 && r[1] == 0 && r[2] == DAP_ACK_FAULT && d.st.faults == 1);
	/* match: wait for CTRL/STAT's acks, under a mask */
	CMD(0x05, 0, 2, 0x20, W(0xA0000000), 0x16, W(0xA0000000));
	CHECK(rn == 3 && r[1] == 2 && r[2] == 1);
	CMD(0x05, 0, 1, 0x16, W(0x00000000));
	CHECK(r[2] == (DAP_ACK_OK | DAP_MISMATCH));
	/* WriteABORT */
	CMD(0x08, 0, W(0x1E)); CHECK(rn == 2 && r[1] == 0 && t.abort == 0x1E);
	/* SWJ_Pins: nRESET low, then let go */
	CMD(0x10, 0x00, 0x80, W(0)); CHECK(rn == 2 && t.pins_sel == 0x80 && t.pins_out == 0);
	CMD(0x10, 0x80, 0x80, W(1000)); CHECK(r[1] & 0x80);
	/* SWD_Sequence: 8 bits out, 4 in */
	CMD(0x1D, 2, 8, 0x55, 0x84);
	CHECK(rn == 3 && r[1] == 0 && r[2] == 0xA5 && t.nseq == 8 && t.seq[0] == 0x55);
	/* several commands in one packet */
	CMD(0x7E, 2, 0x11, W(1000000), 0x05, 0, 1, 0x02);
	CHECK(r[0] == 0x7E && r[1] == 2 && r[2] == 0x11 && r[3] == 0 && r[4] == 0x05 && r[5] == 1 && word(7) == 0x0BC11477);
	CMD(0x09, 100, 0); CHECK(rn == 2 && r[0] == 0x09);
	CMD(0x0A); CHECK(rn == 3 && r[0] == 0x0A && r[2] == 0);
	CMD(0x07); CHECK(rn == 0);                                       /* TransferAbort: no response */
	CMD(0x01, 0, 1); CHECK(rn == 2 && r[1] == 0);
	rn = dap_command(&d, (const uint8_t *)"\x14\x00", 2, r);
	CHECK(rn == 1 && r[0] == 0xFF);                                  /* JTAG_Sequence: not here */
	CMD(0x03); CHECK(rn == 2 && !t.connected && !d.st.connected);
	CHECK(d.st.transfers > 40);
}

/* ---- the console ---- */

static struct vt vt;
static void out(void *ctx, const char *s) { (void)ctx; vt_feed(&vt, s); }
static int row_has(int row, const char *s) { return strstr(vt_row(&vt, row), s) != 0; }
static enum tbn_act keys(struct tbn_form *f, const char *s) {
	enum tbn_act a = TBN_ACT_NONE;
	for (; *s; s++) { enum tbn_act x = tbn_form_key(f, *s); if (x != TBN_ACT_NONE) a = x; }
	return a;
}
static int id_answer;
static int fake_idcode(uint32_t *v) { if (id_answer) return id_answer; *v = 0x0BC11477; return 0; }

static void test_console(void) {
	static struct tbn_form f;
	static struct probe_cfg c;
	static struct dap_stats st;
	struct probe_app app = { &c, &st, 0, fake_idcode, "" };
	probe_cfg_defaults(&c);
	CHECK(probe_cfg_valid(&c) && c.swclk == 0 && c.swdio == 3 && c.nreset == 2);
	probe_console_bind(&c, "1.0");
	c.ui = TBUI_FULL;
	vt_init(&vt);
	tbn_form_init(&f, &probe_tool, &app, &c.ui, &c.theme, 1, out, NULL);
	tbn_form_terminal(&f);
	CHECK(vt.bad == 0 && vt_unpainted(&vt) == 0 && vt_count_bg(&vt, 5, 27) >= 20 && vt_at(&vt, 13, 6)->fg != 203);
	CHECK(row_has(1, "probe 1.0") && row_has(1, "debug probe (SWD)"));
	CHECK(row_has(5, "SWCLK pin") && row_has(5, "GPIO0 (IO 1)") && row_has(6, "GPIO3 (IO 4)") && row_has(7, "GPIO2 (IO 3)"));
	CHECK(row_has(13, "Ready for OpenOCD, probe-rs or pyOCD"));
	CHECK(row_has(14, "SWCLK IO 1 (GPIO0), SWDIO IO 4 (GPIO3)") && row_has(15, "nRESET IO 3 (GPIO2)"));
	CHECK(keys(&f, ":swdio gpio0\r") == TBN_ACT_NONE && c.swdio == 3 && row_has(22, "GPIO0 is both SWCLK and SWDIO"));
	CHECK(keys(&f, ":nreset none\r") == TBN_ACT_APPLY && c.nreset == -1 && row_has(15, "nRESET none"));
	CHECK(keys(&f, ":speed 4000\r") == TBN_ACT_APPLY && c.khz == 4000);
	CHECK(keys(&f, ":idcode\r") == TBN_ACT_NONE && row_has(22, "DPIDR 0x0BC11477: ARM, DPv1, part 0xBC, revision 0"));
	CHECK(row_has(14, "DPIDR 0x0BC11477"));
	id_answer = 7;
	CHECK(keys(&f, ":idcode\r") == TBN_ACT_NONE && row_has(22, "No answer from a target (ACK 7)"));
	id_answer = -1;
	CHECK(keys(&f, ":idcode\r") == TBN_ACT_NONE && row_has(22, "a debugger is connected"));
	st.connected = 1; st.commands = 120; st.transfers = 300; st.dpidr = 0x0BC12477; st.hz = 4000000;
	app.busy = 1;
	tbn_form_status(&f);
	CHECK(row_has(13, "Debugging: 120 commands, 300 SWD transfers."));
	CHECK(row_has(14, "The target: DPIDR 0x0BC12477: ARM, DPv2"));
	CHECK(vt.bad == 0 && vt_unpainted(&vt) == 0);
	char s[80];
	probe_dpidr_text(0x4C013477, s, sizeof s);
	CHECK(strstr(s, "ARM") != NULL);
}

int main(void) {
	test_dap();
	test_console();
	printf("probe tests: %d checks, %d failed\n", checks, failed);
	return failed ? 1 : 0;
}
