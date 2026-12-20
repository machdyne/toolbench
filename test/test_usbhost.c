/*
 * Toolbench usbhost: host tests (make -C test): a keyboard's reports as
 * typing (three layouts, the keys a terminal knows, Caps Lock, Ctrl, Alt,
 * repeats), a mouse's, descriptors in words, and the console as a VT100
 * shows it.
 */

#include <stdio.h>
#include <string.h>
#include "usbhost.h"
#include "vtb.h"

static int checks, failed;
#define CHECK(c) do { checks++; if (!(c)) { failed++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
#define CHECKS(got, want) do { checks++; if (strcmp((got), (want))) { failed++; printf("FAIL %s:%d: got \"%s\", want \"%s\"\n", __FILE__, __LINE__, (got), (want)); } } while (0)

static struct uh_cfg cfg;
static struct uh_kbd kb;
static char out[256];
static int outn;

/* a report: modifiers, then up to six keys */
static const char *rep(uint8_t mods, uint8_t k1, uint8_t k2) {
	uint8_t r[8] = { mods, 0, k1, k2, 0, 0, 0, 0 };
	outn = uh_kbd_report(&kb, &cfg, r, 8, out, sizeof out);
	out[outn] = 0;
	return out;
}
/* a key pressed and let go */
static const char *tap(uint8_t mods, uint8_t k) {
	static char got[64];
	snprintf(got, sizeof got, "%s", rep(mods, k, 0));
	rep(mods, 0, 0);
	return got;
}
/* letters and digits as key codes */
static uint8_t kc(char c) {
	if (c >= 'a' && c <= 'z') return (uint8_t)(0x04 + c - 'a');
	if (c >= '1' && c <= '9') return (uint8_t)(0x1e + c - '1');
	if (c == '0') return 0x27;
	return 0;
}
static const char *word(const char *w, uint8_t mods) {
	static char got[64];
	got[0] = 0;
	for (; *w; w++) strcat(got, tap(mods, kc(*w)));
	return got;
}

static void test_keyboard(void) {
	uh_cfg_defaults(&cfg);
	CHECK(uh_cfg_valid(&cfg) && cfg.layout == UH_LAYOUT_US && cfg.enter == UH_ENTER_CR && cfg.uart_tx == -1);
	memset(&kb, 0, sizeof kb);
	CHECKS(word("hello", 0), "hello");
	CHECKS(word("hello", 0x02), "HELLO");
	CHECKS(word("1234567890", 0), "1234567890");
	CHECKS(word("1234567890", 0x20), "!@#$%^&*()");
	CHECKS(tap(0, 0x2d), "-");
	CHECKS(tap(0x02, 0x34), "\"");
	CHECKS(tap(0x02, 0x38), "?");
	CHECKS(tap(0, 0x28), "\r");
	cfg.enter = UH_ENTER_CRLF;
	CHECKS(tap(0, 0x28), "\r\n");
	cfg.enter = UH_ENTER_LF;
	CHECKS(tap(0, 0x58), "\n");          /* the keypad's Enter */
	cfg.enter = UH_ENTER_CR;
	CHECKS(tap(0, 0x2a), "\b");
	CHECKS(tap(0, 0x2b), "\t");
	CHECKS(tap(0x02, 0x2b), "\x1b[Z");
	CHECKS(tap(0, 0x29), "\x1b");
	CHECKS(tap(0, 0x52), "\x1b[A");
	CHECKS(tap(0, 0x50), "\x1b[D");
	CHECKS(tap(0, 0x4c), "\x1b[3~");
	CHECKS(tap(0, 0x3a), "\x1bOP");
	CHECKS(tap(0, 0x45), "\x1b[24~");
	CHECKS(tap(0, 0x59), "1");
	/* Ctrl: control codes */
	CHECKS(tap(0x01, kc('c')), "\x03");
	CHECKS(tap(0x10, kc('a')), "\x01");
	CHECKS(tap(0x01, 0x2f), "\x1b");      /* Ctrl+[ */
	CHECKS(tap(0x01, kc('1')), "1");      /* no control code: the key */
	/* Alt: ESC first */
	CHECKS(tap(0x04, kc('x')), "\x1bx");
	/* Caps Lock: letters only */
	CHECKS(tap(0, 0x39), "");
	CHECK(kb.caps == 1);
	CHECKS(word("ab1", 0), "AB1");
	CHECKS(word("ab", 0x02), "ab");
	tap(0, 0x39);
	CHECKS(word("ab", 0), "ab");
	/* two keys in one report, and a held key not again */
	CHECKS(rep(0, kc('a'), kc('b')), "ab");
	CHECKS(rep(0, kc('a'), kc('b')), "");
	CHECKS(rep(0, kc('b'), 0), "");
	CHECKS(rep(0, kc('b'), kc('c')), "c");
	/* rollover (too many keys): ignored, nothing let go */
	uint8_t roll[8] = { 0, 0, 1, 1, 1, 1, 1, 1 };
	CHECK(uh_kbd_report(&kb, &cfg, roll, 8, out, sizeof out) == 0 && kb.keys[0] == kc('b'));
	rep(0, 0, 0);
	/* repeat: 0.5 s, then every 33 ms */
	CHECKS(rep(0, kc('z'), 0), "z");
	CHECK(uh_kbd_tick(&kb, &cfg, 499, out, sizeof out) == 0);
	CHECK(uh_kbd_tick(&kb, &cfg, 1, out, sizeof out) == 1 && out[0] == 'z');
	CHECK(uh_kbd_tick(&kb, &cfg, 100, out, sizeof out) == 3 && !strcmp(out, "zzz"));
	CHECKS(rep(0x02, kc('z'), 0), "");    /* Shift now: the repeats follow */
	CHECK(uh_kbd_tick(&kb, &cfg, 33, out, sizeof out) == 1 && out[0] == 'Z');
	rep(0, 0, 0);
	CHECK(uh_kbd_tick(&kb, &cfg, 1000, out, sizeof out) == 0);
	cfg.repeat = 0;
	rep(0, kc('q'), 0);
	CHECK(uh_kbd_tick(&kb, &cfg, 1000, out, sizeof out) == 0);
	rep(0, 0, 0);
	cfg.repeat = 1;
	CHECK(uh_kbd_report(&kb, &cfg, (const uint8_t *)"\0", 1, out, sizeof out) == 0);

	/* UK */
	cfg.layout = UH_LAYOUT_UK;
	CHECKS(tap(0x02, kc('2')), "\"");
	CHECKS(tap(0x02, kc('3')), "\xc2\xa3");
	CHECKS(tap(0x02, 0x34), "@");
	CHECKS(tap(0, 0x32), "#");
	CHECKS(tap(0, 0x64), "\\");
	CHECKS(tap(0x40, kc('4')), "\xe2\x82\xac");
	/* German: QWERTZ, umlauts, AltGr */
	cfg.layout = UH_LAYOUT_DE;
	CHECKS(word("yz", 0), "zy");
	CHECKS(tap(0x02, kc('7')), "/");
	CHECKS(tap(0x02, kc('3')), "\xc2\xa7");
	CHECKS(tap(0, 0x33), "\xc3\xb6");
	CHECKS(tap(0x02, 0x34), "\xc3\x84");
	CHECKS(tap(0, 0x2d), "\xc3\x9f");
	CHECKS(tap(0x02, 0x2d), "?");
	CHECKS(tap(0, 0x38), "-");
	CHECKS(tap(0, 0x64), "<");
	CHECKS(tap(0x40, kc('q')), "@");
	CHECKS(tap(0x40, kc('8')), "[");
	CHECKS(tap(0x40, 0x64), "|");
	CHECKS(tap(0x05, kc('e')), "\xe2\x82\xac");    /* Ctrl+Alt as AltGr */
	CHECKS(tap(0x40, kc('x')), "");                /* AltGr with nothing on it */
	tap(0, 0x39);
	CHECKS(tap(0, 0x2f), "\xc3\x9c");              /* Caps Lock: umlauts too */
	CHECKS(tap(0, 0x2d), "\xc3\x9f");              /* not ß */
	tap(0, 0x39);
	cfg.layout = UH_LAYOUT_US;
}

static void test_words(void) {
	char s[200];
	const uint8_t m1[4] = { 0x01, 3, 0xff, 1 };
	uh_mouse_text(m1, 4, s, sizeof s);
	CHECKS(s, "left, x +3 y -1, wheel +1");
	const uint8_t m2[3] = { 0x06, 0, 0 };
	uh_mouse_text(m2, 3, s, sizeof s);
	CHECKS(s, "right+middle, x +0 y +0");
	const uint8_t r[8] = { 2, 0, 4, 0, 0, 0, 0, 0 };
	CHECK(uh_report_line(1, 0, 1, r, 8, s, sizeof s) == (int)strlen(s) && strlen(s) == 39);
	CHECKS(s, "1.0 keyboard: 02 00 04 00 00 00 00 00\r\n");
	uh_report_line(2, 1, 0, r, 3, s, sizeof s);
	CHECKS(s, "2.1 hid: 02 00 04\r\n");
	uh_visible("ab\r\x1b[A\x03\x1b[15~\xc3\xa4\x1bx", 16, s, sizeof s);
	CHECKS(s, "ab^M<up>^C<F5>\xc3\xa4^[x");
	uh_visible("abcdef", 6, s, 4);
	CHECKS(s, "abc");
	/* UTF-16 strings */
	const uint8_t d1[] = { 14, 3, 'L', 0, 'o', 0, 'g', 0, 'i', 0, ' ', 0, ' ', 0 };
	uh_utf16(d1, sizeof d1, s, sizeof s);
	CHECKS(s, "Logi");
	const uint8_t d2[] = { 8, 3, 0xe4, 0, 0xac, 0x20, 'x', 0 };
	uh_utf16(d2, sizeof d2, s, sizeof s);
	CHECKS(s, "\xc3\xa4\xe2\x82\xac" "x");
	uh_utf16(d2, sizeof d2, s, 4);
	CHECKS(s, "\xc3\xa4");
	uh_utf16((const uint8_t[]){ 4, 2, 0, 0 }, 4, s, sizeof s);
	CHECKS(s, "");
	CHECKS(uh_class_name(3, 1, 1, s, sizeof s), "keyboard");
	CHECKS(uh_class_name(8, 6, 0x50, s, sizeof s), "mass storage");
	CHECKS(uh_class_name(9, 0, 0, s, sizeof s), "hub");
	CHECKS(uh_class_name(2, 2, 1, s, sizeof s), "serial (CDC ACM)");
	CHECKS(uh_class_name(0x42, 0, 0, s, sizeof s), "class 0x42");
}

/* a Logitech receiver: a keyboard and a mouse (two HID interfaces) */
static const uint8_t logi_dev[18] = { 18, 1, 0x00, 0x02, 0, 0, 0, 8, 0x6d, 0x04, 0x2f, 0xc5, 0x00, 0x22, 1, 2, 0, 1 };
static const uint8_t logi_cfg[] = {
	9, 2, 59, 0, 2, 1, 0, 0xa0, 49,
	9, 4, 0, 0, 1, 3, 1, 1, 0,
	9, 0x21, 0x11, 0x01, 0, 1, 0x22, 59, 0,
	7, 5, 0x81, 3, 8, 0, 10,
	9, 4, 1, 0, 1, 3, 1, 2, 0,
	9, 0x21, 0x11, 0x01, 0, 1, 0x22, 148, 0,
	7, 5, 0x82, 3, 8, 0, 2,
};
/* a flash drive: mass storage, two bulk endpoints */
static const uint8_t disk_dev[18] = { 18, 1, 0x10, 0x02, 0, 0, 0, 64, 0x81, 0x07, 0x81, 0x55, 0x00, 0x01, 1, 2, 3, 1 };
static const uint8_t disk_cfg[] = {
	9, 2, 32, 0, 1, 1, 0, 0x80, 100,
	9, 4, 0, 0, 2, 8, 6, 0x50, 0,
	7, 5, 0x81, 2, 64, 0, 0,
	7, 5, 0x02, 2, 64, 0, 0,
};

static void dev(struct uh_dev *d, int addr, int speed, const uint8_t *dv, const uint8_t *cf, int cl,
                const char *mfr, const char *prod, const char *serial) {
	memset(d, 0, sizeof *d);
	d->used = 1;
	d->addr = (uint8_t)addr;
	d->speed = (uint8_t)speed;
	d->ready = 1;
	memcpy(d->dev, dv, 18);
	memcpy(d->cfg, cf, (size_t)cl);
	d->cfg_len = (uint16_t)cl;
	snprintf(d->mfr, sizeof d->mfr, "%s", mfr);
	snprintf(d->prod, sizeof d->prod, "%s", prod);
	snprintf(d->serial, sizeof d->serial, "%s", serial);
}

static void test_describe(void) {
	static struct uh_dev d;
	static char s[3000];
	dev(&d, 1, 1, logi_dev, logi_cfg, sizeof logi_cfg, "Logitech", "USB Receiver", "");
	uh_dev_line(&d, s, 200);
	CHECKS(s, "1  046d:c52f  low   Logitech USB Receiver: keyboard, mouse");
	int n = uh_dev_detail(&d, s, sizeof s);
	CHECK(n == (int)strlen(s));
	CHECK(strstr(s, "Device 1: 046d:c52f, low speed, USB 2.00, release 22.00\r\n") == s);
	CHECK(strstr(s, "  Logitech / USB Receiver\r\n") && !strstr(s, "serial number"));
	CHECK(strstr(s, "  configuration 1: 2 interfaces, 98 mA, bus-powered, remote wakeup\r\n"));
	CHECK(strstr(s, "    interface 0: keyboard (03/01/01), 1 endpoint\r\n"));
	CHECK(strstr(s, "      HID 1.11, a 59-byte report descriptor\r\n"));
	CHECK(strstr(s, "      endpoint 0x81: interrupt in, 8 bytes, every 10 ms\r\n"));
	CHECK(strstr(s, "    interface 1: mouse (03/01/02), 1 endpoint\r\n"));
	CHECK(strstr(s, "      endpoint 0x82: interrupt in, 8 bytes, every 2 ms\r\n"));
	dev(&d, 2, 0, disk_dev, disk_cfg, sizeof disk_cfg, "Kingston", "Kingston DataTraveler", "0019E06B");
	uh_dev_line(&d, s, 200);
	CHECKS(s, "2  0781:5581  full  Kingston DataTraveler: mass storage");
	uh_dev_detail(&d, s, sizeof s);
	CHECK(strstr(s, "  serial number 0019E06B\r\n") && strstr(s, "200 mA, bus-powered\r\n"));
	CHECK(strstr(s, "      endpoint 0x02: bulk out, 64 bytes\r\n"));
	/* a hub: its class on the device */
	uint8_t hub_dev[18];
	memcpy(hub_dev, disk_dev, 18);
	hub_dev[4] = 9;
	dev(&d, 3, 2, hub_dev, disk_cfg, 9, "", "", "");
	uh_dev_line(&d, s, 200);
	CHECKS(s, "3  0781:5581  high  (no name): hub");
	/* reading, not readable, a cut configuration */
	d.ready = 0;
	uh_dev_line(&d, s, 200);
	CHECKS(s, "3  0000:0000  high  (no name): (reading)");
	d.ready = 2;
	uh_dev_detail(&d, s, sizeof s);
	CHECKS(s, "Device 3  0000:0000  high  (no name): (its descriptors could not be read)\r\n");
	dev(&d, 4, 0, logi_dev, logi_cfg, 40, "Logitech", "USB Receiver", "");
	uh_dev_detail(&d, s, sizeof s);
	CHECK(strstr(s, "(only part of it read)") && strstr(s, "interface 0") && !strstr(s, "interface 1"));
	/* a small buffer: cut, still ended */
	n = uh_dev_detail(&d, s, 60);
	CHECK(n < 60 && n == (int)strlen(s) && s[n - 1] == '\n');
}

/* ---- the console ---- */

static struct vt vt;
static void outv(void *ctx, const char *t) { (void)ctx; vt_feed(&vt, t); }
static int row_has(int r, const char *t) { return strstr(vt_row(&vt, r), t) != 0; }
static enum tbn_act keys(struct tbn_form *f, const char *k) {
	enum tbn_act a = TBN_ACT_NONE;
	for (; *k; k++) { enum tbn_act x = tbn_form_key(f, *k); if (x != TBN_ACT_NONE) a = x; }
	return a;
}

static void test_console(void) {
	static struct tbn_form f;
	static struct uh_cfg c;
	static struct uh_app a;
	char why[100];
	uh_cfg_defaults(&c);
	uh_console_bind(&c, "1.0");
	a.cfg = &c;
	a.vbus = 0;
	c.ui = TBUI_FULL;
	vt_init(&vt);
	tbn_form_init(&f, &uh_tool, &a, &c.ui, &c.theme, 1, outv, NULL);
	tbn_form_terminal(&f);
	CHECK(vt.bad == 0 && vt_unpainted(&vt) == 0);
	CHECK(row_has(1, "usbhost 1.0") && row_has(1, "USB host (the USB-A port)"));
	CHECK(row_has(5, "Port 2") && row_has(5, "typed text") && row_has(5, "UART TX") && row_has(5, "none"));
	CHECK(row_has(6, "Layout") && row_has(6, "US") && row_has(6, "115200"));
	CHECK(row_has(7, "Enter") && row_has(7, "CR") && row_has(7, "Repeat") && row_has(7, "on"));
	CHECK(row_has(10, "USB-A port: no power (VBUS off: the switch by the port turns it on)"));
	CHECK(row_has(11, "(nothing plugged in)") && row_has(13, "goes to the second serial port"));
	/* power, two devices, typing, a mouse */
	a.vbus = 1;
	dev(&a.devs[0], 1, 1, logi_dev, logi_cfg, sizeof logi_cfg, "Logitech", "USB Receiver", "");
	dev(&a.devs[2], 2, 0, disk_dev, disk_cfg, sizeof disk_cfg, "Kingston", "DataTraveler", "0019E06B");
	uh_typed(&a, "hi\r", 3);
	snprintf(a.mouse, sizeof a.mouse, "left, x +3 y -1");
	tbn_form_status(&f);
	CHECK(row_has(10, "USB-A port: powered, 2 devices"));
	CHECK(row_has(11, "1  046d:c52f  low   Logitech USB Receiver: keyboard, mouse"));
	CHECK(row_has(12, "2  0781:5581  full  Kingston DataTraveler: mass storage"));
	CHECK(row_has(14, "Typed: hi^M") && row_has(15, "Mouse: left, x +3 y -1") && row_has(16, "I: the devices in detail"));
	CHECK(vt.bad == 0 && vt_unpainted(&vt) == 0);
	/* typing kept: the last of it */
	for (int i = 0; i < 30; i++) uh_typed(&a, "abc\x1b[A", 6);
	CHECK(strlen(a.typed) < sizeof a.typed && strstr(a.typed, "abc<up>") && a.typed[strlen(a.typed) - 1] == '>');
	uh_typed(&a, "\xc3\xa4\xc3\xa4\xc3\xa4\xc3\xa4\xc3\xa4\xc3\xa4\xc3\xa4\xc3\xa4\xc3\xa4\xc3\xa4", 20);
	CHECK((a.typed[0] & 0xC0) != 0x80);
	/* I: the devices in detail; any key back */
	CHECK(keys(&f, "i") == TBN_ACT_NONE && tbn_form_tick(&f, 200) == TBN_ACT_NONE && tbn_form_page_shown(&f, a.page));
	CHECK(row_has(4, "Device 1: 046d:c52f, low speed") && row_has(3, "USB devices"));
	int found = 0;
	for (int r = 3; r <= 22; r++) found |= row_has(r, "Device 2: 0781:5581");
	CHECK(found);
	CHECK(keys(&f, "x") == TBN_ACT_NONE && row_has(4, "Settings"));
	/* settings */
	CHECK(keys(&f, ":layout de\r") == TBN_ACT_APPLY && c.layout == UH_LAYOUT_DE && row_has(6, "German"));
	CHECK(keys(&f, ":uart 0\r") == TBN_ACT_APPLY && c.uart_tx == 0 && row_has(5, "GPIO0 (IO 1)"));
	CHECK(uh_check(&c, why, sizeof why) == NULL && uh_uart_of_tx(0) == 0);
	CHECK(keys(&f, ":uart 1\r") == TBN_ACT_NONE && c.uart_tx == 0 && row_has(22, "no UART's TX"));
	CHECK(keys(&f, ":uart 22\r") == TBN_ACT_NONE && c.uart_tx == 0);
	CHECK(keys(&f, ":port reports\r") == TBN_ACT_APPLY && c.port == UH_PORT_REPORTS && row_has(5, "HID reports (hex)"));
	CHECK(keys(&f, ":enter crlf\r") == TBN_ACT_APPLY && c.enter == UH_ENTER_CRLF);
	CHECK(keys(&f, ":baud 9600\r") == TBN_ACT_APPLY && c.baud == 9600);
	CHECK(vt.bad == 0 && vt_unpainted(&vt) == 0);
	CHECK(uh_uart_of_tx(4) == 1 && uh_uart_of_tx(8) == 1 && uh_uart_of_tx(12) == 0 && uh_uart_of_tx(16) == 0 &&
	      uh_uart_of_tx(20) == 1 && uh_uart_of_tx(24) == 1 && uh_uart_of_tx(28) == 0 && uh_uart_of_tx(5) == -1);
	/* nothing plugged in, the detail page says so */
	memset(a.devs, 0, sizeof a.devs);
	uh_page(&a);
	CHECK(strstr(a.page, "Nothing is plugged into the USB-A port."));
	/* plain */
	c.ui = TBUI_PLAIN;
	vt_init(&vt);
	tbn_form_init(&f, &uh_tool, &a, &c.ui, &c.theme, 1, outv, NULL);
	tbn_form_terminal(&f);
	CHECK(!vt.esc_seen);
	(void)vt_count_bg;
	(void)vt_at;
}

int main(void) {
	test_keyboard();
	test_words();
	test_describe();
	test_console();
	printf("usbhost tests: %d checks, %d failed\n", checks, failed);
	return failed ? 1 : 0;
}
