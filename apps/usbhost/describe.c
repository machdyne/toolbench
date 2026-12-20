/*
 * Toolbench usbhost: a device's descriptors in words (usbhost.h).
 */

#include <stdio.h>
#include <string.h>
#include "usbhost.h"

static int u16(const uint8_t *p) { return p[0] | p[1] << 8; }

void uh_utf16(const uint8_t *desc, int len, char *s, int n) {
	int at = 0;
	s[0] = 0;
	if (len < 2 || desc[1] != 3) return;
	if (desc[0] < len) len = desc[0];
	for (int i = 2; i + 1 < len; i += 2) {
		unsigned c = (unsigned)u16(desc + i);
		if (c >= 0xD800 && c <= 0xDFFF) c = '?';        /* surrogates: not worth it here */
		char b[4];
		int l;
		if (c < 0x20) { b[0] = '?'; l = 1; }
		else if (c < 0x80) { b[0] = (char)c; l = 1; }
		else if (c < 0x800) { b[0] = (char)(0xC0 | c >> 6); b[1] = (char)(0x80 | (c & 63)); l = 2; }
		else { b[0] = (char)(0xE0 | c >> 12); b[1] = (char)(0x80 | (c >> 6 & 63)); b[2] = (char)(0x80 | (c & 63)); l = 3; }
		if (at + l >= n) break;
		memcpy(s + at, b, (size_t)l);
		at += l;
		s[at] = 0;
	}
	/* trailing spaces (some devices pad) */
	while (at > 0 && s[at - 1] == ' ') s[--at] = 0;
}

const char *uh_class_name(int cls, int sub, int proto, char *s, int n) {
	const char *c;
	switch (cls) {
	case 0x01: c = "audio"; break;
	case 0x02: c = sub == 2 ? "serial (CDC ACM)" : sub == 6 ? "network (CDC ECM)" : sub == 0x0d ? "network (CDC NCM)" : "CDC"; break;
	case 0x03:
		c = proto == 1 ? "keyboard" : proto == 2 ? "mouse" : "HID";
		snprintf(s, (size_t)n, "%s", c);
		return s;
	case 0x05: c = "physical"; break;
	case 0x06: c = "still image (camera)"; break;
	case 0x07: c = "printer"; break;
	case 0x08: c = sub == 6 ? "mass storage" : "mass storage (not SCSI)"; break;
	case 0x09: c = "hub"; break;
	case 0x0a: c = "CDC data"; break;
	case 0x0b: c = "smart card"; break;
	case 0x0d: c = "content security"; break;
	case 0x0e: c = "video"; break;
	case 0x0f: c = "healthcare"; break;
	case 0x10: c = "audio/video"; break;
	case 0x11: c = "billboard"; break;
	case 0xdc: c = "diagnostic"; break;
	case 0xe0: c = proto == 1 && sub == 1 ? "Bluetooth" : "wireless"; break;
	case 0xef: c = "misc"; break;
	case 0xfe: c = sub == 1 ? "DFU" : sub == 3 ? "USB test and measurement" : "application"; break;
	case 0xff: c = "vendor's own"; break;
	default:
		snprintf(s, (size_t)n, "class 0x%02x", cls);
		return s;
	}
	snprintf(s, (size_t)n, "%s", c);
	return s;
}

static const char *speed_name(int sp) { return sp == 1 ? "low" : sp == 2 ? "high" : "full"; }

/* each descriptor in the configuration, in turn: its offset, or -1 */
static int next_desc(const struct uh_dev *d, int at) {
	if (at < 0) return -1;
	int l = d->cfg[at];
	if (l < 2) return -1;
	at += l;
	return at + 2 <= d->cfg_len ? at : -1;
}

void uh_dev_line(const struct uh_dev *d, char *s, int n) {
	char name[140], what[100] = "", b[40];
	if (d->prod[0] && d->mfr[0] && !strstr(d->prod, d->mfr)) snprintf(name, sizeof name, "%s %s", d->mfr, d->prod);
	else snprintf(name, sizeof name, "%s", d->prod[0] ? d->prod : d->mfr[0] ? d->mfr : "(no name)");
	if (d->ready == 1) {
		if (d->dev[4] && d->dev[4] != 0xef) {
			uh_class_name(d->dev[4], d->dev[5], d->dev[6], what, sizeof what);
		} else {
			/* the interfaces' classes (their first settings), each once */
			for (int at = d->cfg_len >= 9 ? 0 : -1; at >= 0 && at + 9 <= d->cfg_len; at = next_desc(d, at)) {
				const uint8_t *p = d->cfg + at;
				if (p[1] != 4 || p[0] < 9 || p[3] != 0) continue;
				uh_class_name(p[5], p[6], p[7], b, sizeof b);
				if (p[5] == 0x0a) continue;                     /* CDC data: part of its CDC */
				if (strstr(what, b)) continue;
				if ((int)(strlen(what) + strlen(b) + 3) >= (int)sizeof what) break;
				if (what[0]) strcat(what, ", ");
				strcat(what, b);
			}
		}
	}
	if (d->ready == 2) snprintf(what, sizeof what, "(its descriptors could not be read)");
	if (!d->ready) snprintf(what, sizeof what, "(reading)");
	snprintf(s, (size_t)n, "%-2d %04x:%04x  %-4s  %s%s%s", d->addr, d->ready == 1 ? u16(d->dev + 8) : 0,
	         d->ready == 1 ? u16(d->dev + 10) : 0, speed_name(d->speed), name, what[0] ? ": " : "", what);
}

static int line(char *out, int at, int max, const char *fmt, ...) __attribute__((format(printf, 4, 5)));

#include <stdarg.h>
static int line(char *out, int at, int max, const char *fmt, ...) {
	if (at >= max - 3) return at;
	va_list ap;
	va_start(ap, fmt);
	int l = vsnprintf(out + at, (size_t)(max - at - 2), fmt, ap);
	va_end(ap);
	if (l > max - at - 3) l = max - at - 3;
	at += l;
	out[at++] = '\r';
	out[at++] = '\n';
	out[at] = 0;
	return at;
}

static const char *bcd(int v, char *s, int n) {
	snprintf(s, (size_t)n, "%x.%02x", v >> 8, v & 0xff);
	return s;
}

int uh_dev_detail(const struct uh_dev *d, char *out, int max) {
	int at = 0;
	char a[24], b[24], c[60];
	out[0] = 0;
	if (d->ready != 1) {
		char l[200];
		uh_dev_line(d, l, sizeof l);
		return line(out, at, max, "Device %s", l);
	}
	const uint8_t *dv = d->dev;
	at = line(out, at, max, "Device %d: %04x:%04x, %s speed, USB %s, release %s", d->addr, u16(dv + 8), u16(dv + 10),
	          speed_name(d->speed), bcd(u16(dv + 2), a, sizeof a), bcd(u16(dv + 12), b, sizeof b));
	if (d->mfr[0] || d->prod[0]) at = line(out, at, max, "  %s%s%s", d->mfr, d->mfr[0] && d->prod[0] ? " / " : "", d->prod);
	if (d->serial[0]) at = line(out, at, max, "  serial number %s", d->serial);
	if (dv[4]) at = line(out, at, max, "  class %s (%02x/%02x/%02x)", uh_class_name(dv[4], dv[5], dv[6], c, sizeof c), dv[4], dv[5], dv[6]);
	if (d->cfg_len < 9 || d->cfg[1] != 2) return line(out, at, max, "  (no configuration descriptor)");
	const uint8_t *cf = d->cfg;
	int total = u16(cf + 2);
	at = line(out, at, max, "  configuration %d: %d interface%s, %d mA, %s%s%s", cf[5], cf[4], cf[4] == 1 ? "" : "s",
	          cf[8] * 2, cf[7] & 0x40 ? "self-powered" : "bus-powered", cf[7] & 0x20 ? ", remote wakeup" : "",
	          total > d->cfg_len ? " (only part of it read)" : "");
	for (int i = next_desc(d, 0); i >= 0 && i + 2 <= d->cfg_len; i = next_desc(d, i)) {
		const uint8_t *p = d->cfg + i;
		if (i + p[0] > d->cfg_len) break;
		if (p[1] == 4 && p[0] >= 9) {
			uh_class_name(p[5], p[6], p[7], c, sizeof c);
			if (p[3]) at = line(out, at, max, "    interface %d (alternate %d): %s, %d endpoint%s", p[2], p[3], c, p[4], p[4] == 1 ? "" : "s");
			else at = line(out, at, max, "    interface %d: %s (%02x/%02x/%02x), %d endpoint%s", p[2], c, p[5], p[6], p[7], p[4], p[4] == 1 ? "" : "s");
		} else if (p[1] == 5 && p[0] >= 7) {
			static const char *const type[4] = { "control", "isochronous", "bulk", "interrupt" };
			int t = p[3] & 3, iv = p[6];
			char every[32] = "";
			if (t == 3) {
				if (d->speed == 2) snprintf(every, sizeof every, ", every %d us", 125 << (iv ? iv - 1 : 0));
				else snprintf(every, sizeof every, ", every %d ms", iv);
			}
			at = line(out, at, max, "      endpoint 0x%02x: %s %s, %d bytes%s", p[2], type[t], p[2] & 0x80 ? "in" : "out",
			          u16(p + 4) & 0x7ff, every);
		} else if (p[1] == 0x21 && p[0] >= 9 && p[5] >= 1) {
			at = line(out, at, max, "      HID %s, a %d-byte report descriptor", bcd(u16(p + 2), a, sizeof a), u16(p + 7));
		}
	}
	return at;
}
