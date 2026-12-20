/*
 * Toolbench usbhost: a USB keyboard's boot reports as typing (usbhost.h).
 * Three layouts (US, UK, German); the keys a terminal knows (arrows,
 * Home, F1..) as VT100 escapes; Ctrl+letter as control codes; Alt as an
 * ESC before the key; Caps Lock; a held key repeats (0.5 s, then 30 a
 * second).
 */

#include <stdio.h>
#include <string.h>
#include "usbhost.h"

#define M_CTRL 0x11
#define M_SHIFT 0x22
#define M_LALT 0x04
#define M_RALT 0x40

struct layout {
	const char *digits_shift[10];   /* 1..9, 0 */
	const char *punct[12][2];       /* keys 0x2D..0x38: plain, shifted */
	const char *nonus[2];           /* key 0x64 (the ISO key by left Shift) */
	int swap_yz;
	const char *caps_keys;          /* besides letters: keys Caps Lock shifts */
	struct { uint8_t key; const char *s; } altgr[12];
};

static const struct layout layouts[UH_LAYOUTS] = {
	[UH_LAYOUT_US] = {
		{ "!", "@", "#", "$", "%", "^", "&", "*", "(", ")" },
		{ { "-", "_" }, { "=", "+" }, { "[", "{" }, { "]", "}" }, { "\\", "|" }, { "#", "~" },
		  { ";", ":" }, { "'", "\"" }, { "`", "~" }, { ",", "<" }, { ".", ">" }, { "/", "?" } },
		{ "\\", "|" }, 0, "", { { 0, 0 } },
	},
	[UH_LAYOUT_UK] = {
		{ "!", "\"", "\xc2\xa3", "$", "%", "^", "&", "*", "(", ")" },
		{ { "-", "_" }, { "=", "+" }, { "[", "{" }, { "]", "}" }, { "\\", "|" }, { "#", "~" },
		  { ";", ":" }, { "'", "@" }, { "`", "\xc2\xac" }, { ",", "<" }, { ".", ">" }, { "/", "?" } },
		{ "\\", "|" }, 0, "",
		{ { 0x21, "\xe2\x82\xac" }, { 0x35, "\xc2\xa6" }, { 0, 0 } },
	},
	[UH_LAYOUT_DE] = {
		{ "!", "\"", "\xc2\xa7", "$", "%", "&", "/", "(", ")", "=" },
		{ { "\xc3\x9f", "?" }, { "\xc2\xb4", "`" }, { "\xc3\xbc", "\xc3\x9c" }, { "+", "*" }, { "#", "'" },
		  { "#", "'" }, { "\xc3\xb6", "\xc3\x96" }, { "\xc3\xa4", "\xc3\x84" }, { "^", "\xc2\xb0" },
		  { ",", ";" }, { ".", ":" }, { "-", "_" } },
		{ "<", ">" }, 1, "\x2f\x33\x34",
		{ { 0x14, "@" }, { 0x08, "\xe2\x82\xac" }, { 0x1f, "\xc2\xb2" }, { 0x20, "\xc2\xb3" }, { 0x24, "{" },
		  { 0x25, "[" }, { 0x26, "]" }, { 0x27, "}" }, { 0x2d, "\\" }, { 0x30, "~" }, { 0x64, "|" },
		  { 0x10, "\xc2\xb5" } },
	},
};

static const char *const fkeys[12] = { "\x1bOP", "\x1bOQ", "\x1bOR", "\x1bOS", "\x1b[15~", "\x1b[17~",
                                       "\x1b[18~", "\x1b[19~", "\x1b[20~", "\x1b[21~", "\x1b[23~", "\x1b[24~" };
/* 0x49 Insert .. 0x52 Up */
static const char *const nav[10] = { "\x1b[2~", "\x1b[H", "\x1b[5~", "\x1b[3~", "\x1b[F", "\x1b[6~",
                                     "\x1b[C", "\x1b[D", "\x1b[B", "\x1b[A" };

static int put(char *out, int at, int n, const char *s) {
	int l = (int)strlen(s);
	if (at + l > n) return at;
	memcpy(out + at, s, (size_t)l);
	return at + l;
}

/* one key down: its bytes into out at `at`; the new end */
static int key(const struct uh_kbd *k, const struct uh_cfg *c, uint8_t kc, uint8_t mods, char *out, int at, int n) {
	const struct layout *L = &layouts[c->layout >= 0 && c->layout < UH_LAYOUTS ? c->layout : 0];
	int shift = !!(mods & M_SHIFT), ctrl = !!(mods & M_CTRL);
	int altgr = !!(mods & M_RALT) || (c->layout != UH_LAYOUT_US && (mods & 0x05) == 0x05);
	int alt = !altgr && (mods & M_LALT);
	char one[2] = { 0, 0 };
	const char *s = NULL;

	if (kc == 0x28 || kc == 0x58) s = c->enter == UH_ENTER_LF ? "\n" : c->enter == UH_ENTER_CRLF ? "\r\n" : "\r";
	else if (kc == 0x29) s = "\x1b";
	else if (kc == 0x2a) s = "\b";
	else if (kc == 0x2b) s = shift ? "\x1b[Z" : "\t";
	else if (kc == 0x2c) s = " ";
	else if (kc >= 0x3a && kc <= 0x45) s = fkeys[kc - 0x3a];
	else if (kc >= 0x49 && kc <= 0x52) s = nav[kc - 0x49];
	else if (kc >= 0x54 && kc <= 0x63) s = (const char *[]){ "/", "*", "-", "+", "", "1", "2", "3", "4", "5", "6",
	                                                          "7", "8", "9", "0", "." }[kc - 0x54];
	if (s) {
		if (alt) at = put(out, at, n, "\x1b");
		return put(out, at, n, s);
	}
	if (altgr) {
		for (int i = 0; i < 12 && L->altgr[i].key; i++)
			if (L->altgr[i].key == kc) return put(out, at, n, L->altgr[i].s);
		return at;
	}
	int caps_key = (kc >= 0x04 && kc <= 0x1d) || (kc >= 0x2d && kc <= 0x38 && strchr(L->caps_keys, kc));
	int up = shift ^ (k->caps && caps_key);
	if (kc >= 0x04 && kc <= 0x1d) {
		int l = kc - 0x04;
		if (L->swap_yz && l == 'y' - 'a') l = 'z' - 'a';
		else if (L->swap_yz && l == 'z' - 'a') l = 'y' - 'a';
		one[0] = (char)((up ? 'A' : 'a') + l);
		s = one;
	} else if (kc >= 0x1e && kc <= 0x27) {
		if (shift) s = L->digits_shift[kc - 0x1e];
		else { one[0] = kc == 0x27 ? '0' : (char)('1' + kc - 0x1e); s = one; }
	} else if (kc >= 0x2d && kc <= 0x38) {
		s = L->punct[kc - 0x2d][up];
	} else if (kc == 0x64) {
		s = L->nonus[shift];
	}
	if (!s) return at;
	/* Ctrl: a control code, for @ A-Z [ \ ] ^ _ (and their lower case) */
	if (ctrl && !s[1] && ((s[0] >= '@' && s[0] <= '_') || (s[0] >= 'a' && s[0] <= 'z'))) {
		one[0] = (char)(s[0] & 0x1f);
		s = one;
		if (!one[0]) return at;
	} else if (ctrl && !s[1] && s[0] == '?') {
		s = "\x7f";
	}
	if (alt) at = put(out, at, n, "\x1b");
	return put(out, at, n, s);
}

static int held(const uint8_t *keys, uint8_t kc) {
	for (int i = 0; i < 6; i++) if (keys[i] == kc) return 1;
	return 0;
}

int uh_kbd_report(struct uh_kbd *k, const struct uh_cfg *c, const uint8_t *r, int len, char *out, int n) {
	int at = 0;
	if (len < 3) return 0;
	uint8_t now[6] = { 0 };
	for (int i = 0; i < 6 && 2 + i < len; i++) now[i] = r[2 + i];
	if (now[0] >= 0x01 && now[0] <= 0x03) return 0;          /* too many keys (rollover): no change */
	uint8_t mods = r[0];
	for (int i = 0; i < 6; i++) {
		uint8_t kc = now[i];
		if (kc < 0x04 || held(k->keys, kc)) continue;
		if (kc == 0x39) { k->caps = !k->caps; continue; }
		int before = at;
		at = key(k, c, kc, mods, out, at, n);
		if (at > before) { k->rkey = kc; k->rwait = 500; }
	}
	if (k->rkey && !held(now, k->rkey)) k->rkey = 0;
	memcpy(k->keys, now, 6);
	k->mods = mods;
	if (at < n) out[at] = 0;
	return at;
}

int uh_kbd_tick(struct uh_kbd *k, const struct uh_cfg *c, uint32_t ms, char *out, int n) {
	int at = 0;
	if (!k->rkey || !c->repeat) return 0;
	while (ms >= k->rwait) {
		ms -= k->rwait;
		k->rwait = 33;
		at = key(k, c, k->rkey, k->mods, out, at, n);
	}
	k->rwait -= ms;
	if (at < n) out[at] = 0;
	return at;
}

void uh_mouse_text(const uint8_t *r, int len, char *s, int n) {
	if (len < 3) { snprintf(s, (size_t)n, "(a short report)"); return; }
	char b[40] = "";
	static const char *const names[5] = { "left", "right", "middle", "back", "forward" };
	for (int i = 0; i < 5; i++)
		if (r[0] >> i & 1) {
			if (b[0]) strcat(b, "+");
			strcat(b, names[i]);
		}
	int x = (int8_t)r[1], y = (int8_t)r[2], w = len > 3 ? (int8_t)r[3] : 0;
	snprintf(s, (size_t)n, "%s%sx %+d y %+d%s", b, b[0] ? ", " : "", x, y, "");
	if (w) {
		int l = (int)strlen(s);
		snprintf(s + l, (size_t)(n - l), ", wheel %+d", w);
	}
}

int uh_report_line(int addr, int inst, int proto, const uint8_t *r, int len, char *s, int n) {
	int at = snprintf(s, (size_t)n, "%d.%d %s:", addr, inst, proto == 1 ? "keyboard" : proto == 2 ? "mouse" : "hid");
	for (int i = 0; i < len && at + 4 < n; i++) at += snprintf(s + at, (size_t)(n - at), " %02x", r[i]);
	if (at + 3 <= n) at += snprintf(s + at, (size_t)(n - at), "\r\n");
	return at;
}

void uh_visible(const char *in, int len, char *s, int n) {
	static const struct { const char *esc, *name; } named[] = {
		{ "\x1b[A", "<up>" }, { "\x1b[B", "<down>" }, { "\x1b[C", "<right>" }, { "\x1b[D", "<left>" },
		{ "\x1b[H", "<home>" }, { "\x1b[F", "<end>" }, { "\x1b[2~", "<ins>" }, { "\x1b[3~", "<del>" },
		{ "\x1b[5~", "<pgup>" }, { "\x1b[6~", "<pgdn>" }, { "\x1b[Z", "<backtab>" }, { "\x1bOP", "<F1>" },
		{ "\x1bOQ", "<F2>" }, { "\x1bOR", "<F3>" }, { "\x1bOS", "<F4>" },
	};
	int at = 0;
	s[0] = 0;
	for (int i = 0; i < len && at < n - 1;) {
		const char *t = NULL;
		char b[12];
		int used = 1;
		for (size_t j = 0; j < sizeof named / sizeof named[0]; j++) {
			int l = (int)strlen(named[j].esc);
			if (i + l <= len && !memcmp(in + i, named[j].esc, (size_t)l)) { t = named[j].name; used = l; break; }
		}
		if (!t && in[i] == '\x1b' && i + 2 < len && in[i + 1] == '[') {
			/* F5..F12: ESC [ nn ~ */
			int k = i + 2;
			while (k < len && in[k] >= '0' && in[k] <= '9') k++;
			if (k < len && in[k] == '~' && k - i - 2 == 2) {
				static const int codes[8] = { 15, 17, 18, 19, 20, 21, 23, 24 };
				int v = (in[i + 2] - '0') * 10 + in[i + 3] - '0';
				for (int f = 0; f < 8; f++)
					if (codes[f] == v) { snprintf(b, sizeof b, "<F%d>", f + 5); t = b; used = k - i + 1; }
			}
		}
		if (!t) {
			unsigned char ch = (unsigned char)in[i];
			if (ch == '\r') t = "^M";
			else if (ch == '\n') t = "^J";
			else if (ch == '\t') t = "^I";
			else if (ch == 0x7f) t = "^?";
			else if (ch < 32) { b[0] = '^'; b[1] = (char)(ch + '@'); b[2] = 0; t = b; }
			else {
				/* a character: as is (UTF-8 too) */
				int l = ch < 0x80 ? 1 : ch >= 0xF0 ? 4 : ch >= 0xE0 ? 3 : 2;
				if (i + l > len || at + l > n - 1) break;
				memcpy(s + at, in + i, (size_t)l);
				at += l;
				i += l;
				s[at] = 0;
				continue;
			}
		}
		int l = (int)strlen(t);
		if (at + l > n - 1) break;
		memcpy(s + at, t, (size_t)l);
		at += l;
		i += used;
		s[at] = 0;
	}
}
