/*
 * Toolbench prog: host tests (make -C test): serprog as flashrom speaks
 * it, against an SPI NOR flash modelled here, and the console as a VT100
 * shows it.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "prog.h"
#include "vt.h"

static int checks, failed;
#define CHECK(c) do { checks++; if (!(c)) { failed++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

/* ---- an SPI NOR flash (W25Q-like, 64 KB here) ---- */

#define FSIZE 65536
static uint8_t mem[FSIZE];
static struct { int sel, n, wel, pins; uint8_t cmd; uint32_t addr; int ops, cs_errors; uint32_t hz; } fl;

static uint8_t flash_byte(uint8_t in) {
	int i = fl.n++;
	if (i == 0) { fl.cmd = in; fl.addr = 0; if (in == 0x06) fl.wel = 1; if (in == 0x04) fl.wel = 0; return 0xFF; }
	switch (fl.cmd) {
	case 0x9F: return i == 1 ? 0xEF : i == 2 ? 0x40 : i == 3 ? 0x18 : 0xFF;
	case 0x05: return fl.wel ? 0x02 : 0x00;
	case 0x03: case 0x02: case 0x20:
		if (i <= 3) {
			fl.addr = fl.addr << 8 | in;
			if (i == 3 && fl.cmd == 0x20 && fl.wel) { memset(mem + (fl.addr & ~0xFFFu) % FSIZE, 0xFF, 4096); fl.wel = 0; }
			return 0xFF;
		}
		if (fl.cmd == 0x03) return mem[(fl.addr + (uint32_t)i - 4) % FSIZE];
		if (fl.cmd == 0x02 && fl.wel) {
			uint32_t a = (fl.addr & ~0xFFu) | ((fl.addr + (uint32_t)i - 4) & 0xFF);
			mem[a % FSIZE] &= in;
		}
		return 0xFF;
	default: return 0xFF;
	}
}

static void io_cs(void *ctx, int active) {
	(void)ctx;
	if (active == fl.sel) fl.cs_errors++;
	fl.sel = active;
	if (active) fl.n = 0;
	else { if (fl.cmd == 0x02) fl.wel = 0; fl.ops++; }
}
static void io_xfer(void *ctx, const uint8_t *out, uint8_t *in, uint32_t n) {
	(void)ctx;
	for (uint32_t i = 0; i < n; i++) {
		uint8_t b = flash_byte(out ? out[i] : 0xFF);
		if (!fl.sel) b = 0xFF, fl.cs_errors++;
		if (in) in[i] = b;
	}
}
static uint32_t io_freq(void *ctx, uint32_t hz) { (void)ctx; uint32_t d = (31250000 + hz - 1) / hz; fl.hz = 31250000 / d; return fl.hz; }
static void io_pins(void *ctx, int on) { (void)ctx; fl.pins = on; }
static const struct sp_io io = { NULL, io_cs, io_xfer, io_freq, io_pins };

/* ---- flashrom's side ---- */

static struct serprog sp;
static uint8_t rx[200000];
static size_t nrx;

/* send bytes (in pieces of `piece`, as USB would), and take what comes back
 * (in pieces of `room`) */
static void send(const uint8_t *b, size_t n, size_t piece, size_t room) {
	size_t i = 0;
	nrx = 0;
	for (int guard = 0; guard < 1000000; guard++) {
		size_t got = sp_out(&sp, rx + nrx, room);
		nrx += got;
		if (i < n && sp_wants(&sp)) {
			size_t k = n - i < piece ? n - i : piece;
			i += sp_feed(&sp, b + i, k);
		} else if (i == n && !got && !sp_busy(&sp)) {
			break;
		}
	}
}
static void sendv(const char *s, size_t n) { send((const uint8_t *)s, n, 64, 64); }

static int op(const uint8_t *w, uint32_t wn, uint32_t rn, size_t piece, size_t room) {
	static uint8_t b[70000];
	b[0] = 0x13;
	b[1] = (uint8_t)wn; b[2] = (uint8_t)(wn >> 8); b[3] = (uint8_t)(wn >> 16);
	b[4] = (uint8_t)rn; b[5] = (uint8_t)(rn >> 8); b[6] = (uint8_t)(rn >> 16);
	memcpy(b + 7, w, wn);
	send(b, 7 + wn, piece, room);
	return nrx == 1 + rn && rx[0] == SP_ACK;
}

static void test_serprog(void) {
	sp_init(&sp, &io);
	memset(mem, 0xFF, sizeof mem);
	for (int i = 0; i < 300; i++) mem[i] = (uint8_t)(i * 7);

	/* flashrom's start: sync, then the queries */
	sendv("\x10", 1);
	CHECK(nrx == 2 && rx[0] == SP_NAK && rx[1] == SP_ACK);
	sendv("\x00", 1);
	CHECK(nrx == 1 && rx[0] == SP_ACK);
	sendv("\x01", 1);
	CHECK(nrx == 3 && rx[0] == SP_ACK && rx[1] == 1 && rx[2] == 0);
	sendv("\x02", 1);
	CHECK(nrx == 33 && rx[0] == SP_ACK);
	CHECK(rx[1] == 0x3F && rx[2] == 0x01 && rx[3] == 0x7F && rx[4] == 0x00);   /* 0x00-0x05; 0x08; 0x10-0x16 */
	sendv("\x03", 1);
	CHECK(nrx == 17 && !memcmp(rx + 1, "Toolbench prog\0\0", 16));
	sendv("\x04\x05\x08\x11", 4);
	CHECK(nrx == 3 + 2 + 4 + 4 && rx[2] == 0xFF && rx[3] == SP_ACK && rx[4] == 0x08);
	CHECK(rx[5] == SP_ACK && rx[6] == 0 && rx[7] == 0 && rx[8] == 0 && rx[9] == SP_ACK);
	/* many queries at once: every answer whole (the command map is 33 bytes) */
	uint8_t many[20];
	memset(many, 0x02, sizeof many);
	send(many, sizeof many, 64, 7);
	CHECK(nrx == 20 * 33);
	sendv("\x12\x08", 2);
	CHECK(nrx == 1 && rx[0] == SP_ACK);
	sendv("\x12\x01", 2);
	CHECK(nrx == 1 && rx[0] == SP_NAK);                         /* parallel: no */
	sendv("\x14\x00\x12\x7a\x00", 5);                            /* 8 MHz */
	CHECK(nrx == 5 && rx[0] == SP_ACK && (rx[1] | rx[2] << 8 | rx[3] << 16) == 7812500 && sp.st.hz == 7812500);
	sendv("\x14\x00\x00\x00\x00", 5);
	CHECK(nrx == 1 && rx[0] == SP_NAK);
	sendv("\x15\x01", 2);
	CHECK(nrx == 1 && rx[0] == SP_ACK && fl.pins == 1 && sp.st.pins);
	sendv("\x16\x00", 2);
	CHECK(nrx == 1 && rx[0] == SP_ACK);
	sendv("\x16\x01", 2);
	CHECK(nrx == 1 && rx[0] == SP_NAK);
	sendv("\x42", 1);
	CHECK(nrx == 1 && rx[0] == SP_NAK);

	/* the JEDEC ID */
	uint8_t w[300];
	w[0] = 0x9F;
	CHECK(op(w, 1, 3, 64, 64) && rx[1] == 0xEF && rx[2] == 0x40 && rx[3] == 0x18);
	CHECK(sp.st.have_jedec && sp.st.jedec[0] == 0xEF && sp.st.jedec[2] == 0x18 && fl.cs_errors == 0);
	/* read 1000 bytes, coming back 13 at a time */
	w[0] = 0x03; w[1] = 0; w[2] = 0; w[3] = 0;
	CHECK(op(w, 4, 1000, 64, 13));
	int same = 1;
	for (int i = 0; i < 1000; i++) if (rx[1 + i] != mem[i]) same = 0;
	CHECK(same && !sp_busy(&sp));
	/* a whole 64 KB read: no limit */
	CHECK(op(w, 4, 65536, 64, 64) && rx[1 + 65535] == mem[65535]);
	/* erase and program a page, the bytes arriving 5 at a time */
	w[0] = 0x06;
	CHECK(op(w, 1, 0, 64, 64));
	w[0] = 0x20; w[1] = 0; w[2] = 0x10; w[3] = 0x00;
	CHECK(op(w, 4, 0, 64, 64) && mem[0x1000] == 0xFF);
	w[0] = 0x06;
	CHECK(op(w, 1, 0, 64, 64));
	w[0] = 0x05;
	CHECK(op(w, 1, 1, 64, 64) && rx[1] == 0x02);
	w[0] = 0x02; w[1] = 0; w[2] = 0x10; w[3] = 0x00;
	for (int i = 0; i < 256; i++) w[4 + i] = (uint8_t)(255 - i);
	CHECK(op(w, 260, 0, 5, 64));
	CHECK(mem[0x1000] == 255 && mem[0x10FF] == 0 && fl.wel == 0);
	w[0] = 0x03; w[1] = 0; w[2] = 0x10; w[3] = 0;
	CHECK(op(w, 4, 256, 64, 64) && rx[1] == 255 && rx[256] == 0);
	/* commands after an operation in the same piece wait for its reading */
	uint8_t two[16] = { 0x13, 1, 0, 0, 2, 0, 0, 0x9F, 0x00, 0x01 };
	send(two, 10, 64, 64);
	CHECK(nrx == 3 + 1 + 3 && rx[0] == SP_ACK && rx[1] == 0xEF && rx[3] == SP_ACK && rx[4] == SP_ACK && rx[5] == 1);
	CHECK(sp.st.ops >= 9 && sp.st.read >= 66000 && sp.st.written >= 260);
	CHECK(fl.cs_errors == 0);
	/* the port closed partway through an operation: chip select let go */
	uint8_t cut[8] = { 0x13, 10, 0, 0, 0, 0, 0, 0x03 };
	send(cut, 8, 64, 64);
	CHECK(sp_busy(&sp) && fl.sel);
	sp_reset(&sp);
	CHECK(!sp_busy(&sp) && !fl.sel);
	sendv("\x00", 1);
	CHECK(nrx == 1 && rx[0] == SP_ACK);
	sendv("\x15\x00", 2);
	CHECK(fl.pins == 0);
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
static int id_busy;
static int fake_id(uint8_t id[3]) {
	if (id_busy) return -1;
	id[0] = 0xC2; id[1] = 0x20; id[2] = 0x17;
	return 0;
}

static void test_console(void) {
	static struct tbn_form f;
	static struct prog_cfg c;
	static struct sp_stats st;
	struct prog_app app = { &c, &st, 0, fake_id, "" };
	prog_cfg_defaults(&c);
	CHECK(prog_cfg_valid(&c) && c.cs == 19 && c.sck == 13 && c.mosi == 17 && c.miso == 15);
	prog_console_bind(&c, "1.0");
	c.ui = TBUI_FULL;
	vt_init(&vt);
	tbn_form_init(&f, &prog_tool, &app, &c.ui, &c.theme, 1, out, NULL);
	tbn_form_terminal(&f);
	CHECK(vt.bad == 0 && vt_unpainted(&vt) == 0 && vt_count_bg(&vt, 5, 27) >= 20 && vt_at(&vt, 13, 6)->fg != 203);
	CHECK(row_has(1, "prog 1.0") && row_has(1, "SPI flash programmer"));
	CHECK(row_has(5, "CS pin") && row_has(5, "GPIO19 (PMOD 1)") && row_has(6, "GPIO13 (PMOD 4)"));
	CHECK(row_has(9, "Speed") && row_has(9, "8000 kHz"));
	CHECK(row_has(12, "flashrom (serprog)") && row_has(13, "flashrom -p serprog:dev=/dev/ttyACM1"));
	CHECK(row_has(14, "CS PMOD 1, SCK PMOD 4, MOSI PMOD 2, MISO PMOD 3"));
	/* a pin used twice: not taken */
	CHECK(keys(&f, ":sck gpio19\r") == TBN_ACT_NONE && c.sck == 13 && row_has(22, "GPIO19 is both CS and SCK"));
	CHECK(keys(&f, ":sck gpio21\r") == TBN_ACT_NONE && row_has(22, "the board's own"));
	CHECK(keys(&f, ":sck gpio12\r") == TBN_ACT_APPLY && c.sck == 12);
	/* Left/Right step over pins in use: SCK (the command chose it) from 12 up: 13, 14 */
	CHECK(f.field == 1);
	CHECK(keys(&f, "\033[C") == TBN_ACT_APPLY && c.sck == 13);
	CHECK(keys(&f, "\033[C") == TBN_ACT_APPLY && c.sck == 14);
	CHECK(keys(&f, "\033[D") == TBN_ACT_APPLY && c.sck == 13);
	/* the speed: steps, and typed */
	CHECK(keys(&f, ":speed 16000\r") == TBN_ACT_APPLY && c.khz == 16000);
	CHECK(keys(&f, ":speed 50000\r") == TBN_ACT_NONE && c.khz == 16000 && row_has(22, "100 to 24000"));
	/* id */
	CHECK(keys(&f, ":id\r") == TBN_ACT_NONE && row_has(22, "JEDEC ID C2 20 17 (Macronix, 8 MB?)"));
	CHECK(row_has(13, "Ready") && row_has(14, "JEDEC ID C2 20 17"));
	id_busy = 1;
	CHECK(keys(&f, ":id\r") == TBN_ACT_NONE && row_has(22, "flashrom is using the chip"));
	/* flashrom at work */
	st.ops = 5; st.read = 4096; st.written = 260; st.have_jedec = 1;
	st.jedec[0] = 0xEF; st.jedec[1] = 0x40; st.jedec[2] = 0x18; st.hz = 7812500;
	app.busy = 1;
	tbn_form_status(&f);
	CHECK(row_has(13, "flashrom at work: 5 operations, 4096 bytes read, 260 written"));
	CHECK(row_has(14, "flashrom read JEDEC ID EF 40 18 (Winbond, 16 MB?)"));
	CHECK(row_has(17, "SPI mode 0 at 7812 kHz (as flashrom set it)"));
	CHECK(vt.bad == 0 && vt_unpainted(&vt) == 0);
	CHECK(prog_maker(0xEF) && !strcmp(prog_maker(0xEF), "Winbond") && !prog_maker(0x42));
	/* help */
	CHECK(keys(&f, "?") == TBN_ACT_NONE && tbn_form_tick(&f, 200) == TBN_ACT_NONE && row_has(4, "SPI flash programmer for flashrom"));
}

int main(void) {
	test_serprog();
	test_console();
	printf("prog tests: %d checks, %d failed\n", checks, failed);
	return failed ? 1 : 0;
}
