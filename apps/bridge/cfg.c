/*
 * Toolbench bridge: settings, checks, engines, PIO frames (bridge.h).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "bridge.h"

void br_defaults(struct br_cfg *c, const struct br_board *b) {
	memset(c, 0, sizeof *c);
	c->magic = BR_MAGIC;
	c->version = BR_VERSION;
	c->size = sizeof *c;
	memcpy(c->port, b->defaults, sizeof c->port);
	c->ui = 3;              /* auto (tbui) */
	c->theme = 0;           /* midnight */
}

int br_valid(const struct br_cfg *c) {
	return c->magic == BR_MAGIC && c->version == BR_VERSION && c->size == sizeof *c;
}

int br_hw_pin(int u, int gpio, char what) {
	if (gpio < 0 || gpio > 29) return 0;
	if ((((gpio + 4) >> 3) & 1) != u) return 0;
	static const char roles[] = "trCR";     /* tx, rx, CTS, RTS */
	return roles[gpio & 3] == what;
}

static int pin_ok(int g) { return g == BR_NONE || (g >= 0 && g <= 29); }

static const char *pin_role(int k) {
	static const char *const r[] = { "TX", "RX", "RTS", "CTS", "DTR" };
	return r[k];
}

static void pins(const struct br_port *p, int g[5]) {
	g[0] = p->tx; g[1] = p->rx; g[2] = p->rts; g[3] = p->cts; g[4] = p->dtr;
}

const char *br_check(const struct br_cfg *c, const struct br_board *b, int i) {
	static char why[64];
	const struct br_port *p = &c->port[i];
	int g[5];
	if (!p->on) return NULL;
	pins(p, g);
	if (p->tx == BR_NONE && p->rx == BR_NONE) return "no TX or RX pin";
	for (int k = 0; k < 5; k++) {
		if (!pin_ok(g[k])) { snprintf(why, sizeof why, "%s: no GPIO%d", pin_role(k), g[k]); return why; }
		if (g[k] == BR_NONE) continue;
		if (b->reserved >> g[k] & 1) {
			snprintf(why, sizeof why, "%s: GPIO%d is the board's own", pin_role(k), g[k]);
			return why;
		}
		for (int l = 0; l < k; l++)
			if (g[l] == g[k]) {
				snprintf(why, sizeof why, "GPIO%d is both %s and %s", g[k], pin_role(l), pin_role(k));
				return why;
			}
		/* a pin of a port before this one: that port keeps it */
		for (int j = 0; j < i; j++) {
			int h[5];
			if (!c->port[j].on) continue;
			pins(&c->port[j], h);
			for (int l = 0; l < 5; l++)
				if (h[l] == g[k]) {
					snprintf(why, sizeof why, "GPIO%d is port %d's %s", g[k], j + 1, pin_role(l));
					return why;
				}
		}
	}
	if (p->baud < BR_BAUD_MIN || p->baud > BR_BAUD_MAX) {
		snprintf(why, sizeof why, "speed %lu: %d to %d", (unsigned long)p->baud, BR_BAUD_MIN, BR_BAUD_MAX);
		return why;
	}
	if (p->bits < 5 || p->bits > 8 || p->stop < 1 || p->stop > 2 || p->parity > BR_PAR_EVEN)
		return "no such format";
	if (p->flow == BR_FLOW_RTSCTS && p->rts == BR_NONE && p->cts == BR_NONE)
		return "flow control needs an RTS or CTS pin";
	return NULL;
}

void br_plan(const struct br_cfg *c, const struct br_board *b, struct br_plan plan[BR_PORTS]) {
	int hw_used[2] = { 0, 0 }, sm_used[2] = { 0, 0 };
	for (int i = 0; i < BR_PORTS; i++) {
		const struct br_port *p = &c->port[i];
		struct br_plan *q = &plan[i];
		memset(q, 0, sizeof *q);
		q->pio = q->sm_tx = q->sm_rx = -1;
		q->engine = BR_ENG_OFF;
		if (!p->on) continue;
		if ((q->why = br_check(c, b, i))) continue;
		for (int u = 0; u < 2; u++) {
			if (hw_used[u]) continue;
			if (p->tx != BR_NONE && !br_hw_pin(u, p->tx, 't')) continue;
			if (p->rx != BR_NONE && !br_hw_pin(u, p->rx, 'r')) continue;
			hw_used[u] = 1;
			q->engine = u ? BR_ENG_UART1 : BR_ENG_UART0;
			q->hw_flow = p->flow == BR_FLOW_RTSCTS &&
			             (p->rts == BR_NONE || br_hw_pin(u, p->rts, 'R')) &&
			             (p->cts == BR_NONE || br_hw_pin(u, p->cts, 'C'));
			break;
		}
		if (q->engine != BR_ENG_OFF) continue;
		int need = (p->tx != BR_NONE) + (p->rx != BR_NONE);
		for (int k = 0; k < 2; k++) {
			if (4 - sm_used[k] < need) continue;
			q->engine = BR_ENG_PIO;
			q->pio = k;
			if (p->tx != BR_NONE) q->sm_tx = sm_used[k]++;
			if (p->rx != BR_NONE) q->sm_rx = sm_used[k]++;
			break;
		}
		if (q->engine == BR_ENG_OFF) q->why = "no free UART";
	}
}

void br_format(const struct br_port *p, char *s, size_t n) {
	snprintf(s, n, "%u%c%u", p->bits, "NOE"[p->parity > 2 ? 0 : p->parity], p->stop);
}

int br_parse_format(const char *s, struct br_port *p) {
	if (strlen(s) != 3) return -1;
	int bits = s[0] - '0', stop = s[2] - '0';
	const char *par = strchr("NOE", toupper((unsigned char)s[1]));
	if (bits < 5 || bits > 8 || stop < 1 || stop > 2 || !par || !s[1]) return -1;
	p->bits = (uint8_t)bits;
	p->parity = (uint8_t)(par - "NOE");
	p->stop = (uint8_t)stop;
	return 0;
}

void br_pin_name(const struct br_board *b, int gpio, char *s, size_t n) {
	if (gpio == BR_NONE) { snprintf(s, n, "-"); return; }
	const char *l = b->labels && gpio >= 0 && gpio <= 29 ? b->labels[gpio] : NULL;
	if (l && *l) snprintf(s, n, "GPIO%d (%s)", gpio, l);
	else snprintf(s, n, "GPIO%d", gpio);
}

/* ---- PIO frames ---- */

int br_frame_bits(const struct br_port *p) {
	return 1 + p->bits + (p->parity != BR_PAR_NONE) + p->stop;
}

int br_frame_rx_bits(const struct br_port *p) {
	return p->bits + (p->parity != BR_PAR_NONE);
}

static int ones(uint32_t v) { int n = 0; for (; v; v &= v - 1) n++; return n; }

uint32_t br_frame_tx(const struct br_port *p, uint8_t data) {
	uint32_t d = data & ((1u << p->bits) - 1);
	uint32_t f = d << 1;                    /* start bit 0 */
	int n = 1 + p->bits;
	if (p->parity != BR_PAR_NONE) {
		int odd = ones(d) & 1;
		/* even: the count with the parity bit is even; odd: odd */
		uint32_t bit = p->parity == BR_PAR_EVEN ? (uint32_t)odd : (uint32_t)!odd;
		f |= bit << n;
		n++;
	}
	for (int i = 0; i < p->stop; i++) f |= 1u << n++;
	return (uint32_t)(n - 1) | f << 5;
}

int br_frame_rx(const struct br_port *p, uint32_t word) {
	if (word == 0xFFFFFFFFu) return -1;
	int n = br_frame_rx_bits(p);
	uint32_t v = word >> (32 - n);
	uint32_t d = v & ((1u << p->bits) - 1);
	if (p->parity != BR_PAR_NONE) {
		int bit = (v >> p->bits) & 1;
		int odd = (ones(d) + bit) & 1;
		if ((p->parity == BR_PAR_ODD) != odd) return -2;
	}
	return (int)d;
}

/* ---- commands ---- */

static int ieq(const char *a, const char *b) {
	while (*a && *b && tolower((unsigned char)*a) == tolower((unsigned char)*b)) a++, b++;
	return !*a && !*b;
}

static int parse_pin(const char *s, int *g) {
	if (ieq(s, "-") || ieq(s, "none") || ieq(s, "off")) { *g = BR_NONE; return 0; }
	if (!strncmp(s, "gpio", 4) || !strncmp(s, "GPIO", 4)) s += 4;
	else if (!strncmp(s, "gp", 2) || !strncmp(s, "GP", 2)) s += 2;
	char *e;
	long v = strtol(s, &e, 10);
	if (!*s || *e || v < 0 || v > 29) return -1;
	*g = (int)v;
	return 0;
}

int br_command_port(struct br_cfg *c, const struct br_board *b, char *args, int *changed,
                    char *err, size_t n) {
	(void)b;
	char *tok[24];
	int nt = 0;
	for (char *s = strtok(args, " \t"); s && nt < 24; s = strtok(NULL, " \t")) tok[nt++] = s;
	if (!nt) { snprintf(err, n, "port 1 to %d, then what to set (help port)", BR_PORTS); return -1; }
	char *e;
	long i = strtol(tok[0], &e, 10) - 1;
	if (*e || i < 0 || i >= BR_PORTS) { snprintf(err, n, "no port %s (1 to %d)", tok[0], BR_PORTS); return -1; }
	struct br_port p = c->port[i];
	for (int k = 1; k < nt; k++) {
		const char *key = tok[k], *val = k + 1 < nt ? tok[k + 1] : NULL;
		int g;
		if (ieq(key, "on")) { p.on = 1; continue; }
		if (ieq(key, "off")) { p.on = 0; continue; }
		if (!val) { snprintf(err, n, "%s: what?", key); return -1; }
		k++;
		if (ieq(key, "tx") || ieq(key, "rx") || ieq(key, "rts") || ieq(key, "cts") || ieq(key, "dtr")) {
			if (parse_pin(val, &g)) { snprintf(err, n, "%s %s: a GPIO from 0 to 29, or -", key, val); return -1; }
			int8_t *f = ieq(key, "tx") ? &p.tx : ieq(key, "rx") ? &p.rx : ieq(key, "rts") ? &p.rts :
			            ieq(key, "cts") ? &p.cts : &p.dtr;
			*f = (int8_t)g;
		} else if (ieq(key, "baud") || ieq(key, "speed")) {
			long v = strtol(val, &e, 10);
			if (*e || v < BR_BAUD_MIN || v > BR_BAUD_MAX) {
				snprintf(err, n, "speed %s: %d to %d", val, BR_BAUD_MIN, BR_BAUD_MAX);
				return -1;
			}
			p.baud = (uint32_t)v;
		} else if (ieq(key, "format")) {
			if (br_parse_format(val, &p)) { snprintf(err, n, "format %s: like 8N1, 7E1, 8O2", val); return -1; }
		} else if (ieq(key, "flow")) {
			if (ieq(val, "none") || ieq(val, "off")) p.flow = BR_FLOW_NONE;
			else if (ieq(val, "rtscts") || ieq(val, "rts/cts") || ieq(val, "on")) p.flow = BR_FLOW_RTSCTS;
			else { snprintf(err, n, "flow %s: none or rtscts", val); return -1; }
		} else if (ieq(key, "follow")) {
			if (ieq(val, "on") || ieq(val, "yes")) p.follow = 1;
			else if (ieq(val, "off") || ieq(val, "no")) p.follow = 0;
			else { snprintf(err, n, "follow %s: on or off", val); return -1; }
		} else {
			snprintf(err, n, "%s: on, off, tx, rx, rts, cts, dtr, baud, format, flow, follow", key);
			return -1;
		}
	}
	c->port[i] = p;
	*changed = (int)i;
	return 1;
}
