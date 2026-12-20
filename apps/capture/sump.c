/*
 * Toolbench capture: the SUMP protocol, the trigger, the samples back (sump.h).
 */

#include <string.h>
#include "sump.h"

void sump_init(struct sump *s) {
	memset(s, 0, sizeof *s);
	s->divider = 99;                /* 1 MHz */
	s->read = s->delay = 4096;
}

static uint32_t le32(const uint8_t *p) {
	return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

enum sump_ev sump_byte(struct sump *s, uint8_t b) {
	if (s->n == 0) {
		if (b < 0x80) {
			switch (b) {
			case 0x00: return SUMP_RESET;
			case 0x01: return SUMP_RUN;
			case 0x02: return SUMP_ID;
			case 0x04: return SUMP_META;
			default: return SUMP_OTHER;
			}
		}
		s->cmd[s->n++] = b;
		return SUMP_NONE;
	}
	s->cmd[s->n++] = b;
	if (s->n < 5) return SUMP_NONE;
	s->n = 0;
	uint32_t v = le32(s->cmd + 1);
	uint8_t c = s->cmd[0];
	if (c >= 0xC0) {
		int st = (c - 0xC0) >> 2;
		switch (c & 3) {
		case 0: s->stage[st].mask = v; break;
		case 1: s->stage[st].value = v; break;
		case 2: s->stage[st].config = v; break;
		default: return SUMP_OTHER;
		}
		return SUMP_SET;
	}
	switch (c) {
	case 0x80: s->divider = v & 0xFFFFFF; return SUMP_SET;
	case 0x81:
		s->read = ((v & 0xFFFF) + 1) * 4;
		s->delay = ((v >> 16) + 1) * 4;
		return SUMP_SET;
	case 0x82: s->flags = v; return SUMP_SET;
	case 0x83: s->delay = (v + 1) * 4; return SUMP_SET;
	case 0x84: s->read = (v + 1) * 4; return SUMP_SET;
	default: return SUMP_OTHER;
	}
}

static size_t put32(uint8_t *o, uint8_t token, uint32_t v) {
	o[0] = token;
	o[1] = (uint8_t)(v >> 24); o[2] = (uint8_t)(v >> 16); o[3] = (uint8_t)(v >> 8); o[4] = (uint8_t)v;
	return 5;
}

size_t sump_meta(uint8_t *out, size_t max, const char *name, const char *version,
                 uint32_t probes, uint32_t memory_bytes, uint32_t max_rate) {
	uint8_t o[160];
	size_t n = 0, k;
	o[n++] = 0x01;                  /* the device's name */
	k = strlen(name); if (k > 60) k = 60;
	memcpy(o + n, name, k); n += k; o[n++] = 0;
	o[n++] = 0x02;                  /* its version ("FPGA" in the spec) */
	k = strlen(version); if (k > 30) k = 30;
	memcpy(o + n, version, k); n += k; o[n++] = 0;
	n += put32(o + n, 0x20, probes);
	n += put32(o + n, 0x21, memory_bytes);
	n += put32(o + n, 0x23, max_rate);
	n += put32(o + n, 0x24, 2);     /* protocol version 2 */
	o[n++] = 0x00;
	if (n > max) return 0;
	memcpy(out, o, n);
	return n;
}

uint32_t sump_groups(const struct sump *s, int groups) {
	uint32_t g = ~(s->flags >> 2) & 0xF;
	return g & ((1u << groups) - 1);
}

/* ---- the trigger ---- */

void trig_setup(struct trig *t, const struct sump *s, uint32_t width_mask) {
	memset(t, 0, sizeof *t);
	/* the stages that look at something, by their level (then their
	 * number); the one marked "start" is the last, if one is */
	int order[4], n = 0;
	for (int level = 0; level < 4; level++)
		for (int i = 0; i < 4; i++)
			if ((s->stage[i].mask & width_mask) && (int)((s->stage[i].config >> 16) & 3) == level) order[n++] = i;
	for (int k = 0; k < n; k++) {
		int i = order[k];
		t->mask[t->n] = s->stage[i].mask & width_mask;
		t->value[t->n] = s->stage[i].value & t->mask[t->n];
		t->n++;
		if (s->stage[i].config & SUMP_START) break;
	}
}

static uint32_t sample_at(const uint8_t *ring, uint32_t ring_samples, int bps, uint64_t s) {
	uint32_t at = (uint32_t)(s % ring_samples);
	return bps == 1 ? ring[at] : (uint32_t)ring[2 * at] | (uint32_t)ring[2 * at + 1] << 8;
}

int64_t trig_scan(struct trig *t, const uint8_t *ring, uint32_t ring_samples, int bps,
                  uint64_t from, uint64_t to) {
	if (!t->n) return (int64_t)from;
	uint64_t s = from;
	/* the last stage, alone: four (8 channels) or two (16) samples a word at a time */
	while (s < to && t->at == t->n - 1) {
		uint32_t m = t->mask[t->at], v = t->value[t->at];
		uint32_t at = (uint32_t)(s % ring_samples);
		uint32_t per = bps == 1 ? 4 : 2;
		if (at % per == 0 && to - s >= per && ring_samples - at >= per) {
			uint32_t w;
			memcpy(&w, ring + at * (uint32_t)bps, 4);
			uint32_t x, hit;
			if (bps == 1) {
				uint32_t M = m * 0x01010101u, V = v * 0x01010101u;
				x = (w ^ V) & M;
				hit = (x - 0x01010101u) & ~x & 0x80808080u;     /* a byte of x is 0 */
				/* bytes with no mask bits are always 0 (any sample matches) */
			} else {
				uint32_t M = m | m << 16, V = v | v << 16;
				x = (w ^ V) & M;
				hit = (x - 0x00010001u) & ~x & 0x80008000u;
			}
			if (!hit) { s += per; continue; }
		}
		if ((sample_at(ring, ring_samples, bps, s) & m) == v) { t->at++; return (int64_t)s; }
		s++;
	}
	/* earlier stages: a sample at a time */
	for (; s < to; s++) {
		uint32_t x = sample_at(ring, ring_samples, bps, s);
		if ((x & t->mask[t->at]) != t->value[t->at]) continue;
		if (++t->at == t->n) return (int64_t)s;
		/* the next stage looks from the next sample on */
		if (t->at == t->n - 1) return trig_scan(t, ring, ring_samples, bps, s + 1, to);
	}
	return -1;
}

/* ---- the samples back ---- */

size_t sump_emit(struct sump_send *q, const uint8_t *ring, uint32_t ring_samples,
                 uint8_t *out, size_t max) {
	int nb = 0;
	for (int g = 0; g < 4; g++) if (q->groups >> g & 1) nb++;
	if (!nb) nb = 1, q->groups = 1;
	size_t n = 0;
	while (q->sent < q->count && n + (size_t)nb <= max) {
		/* newest first */
		int64_t s = q->first + (int64_t)(q->count - 1 - q->sent);
		uint32_t x = s < 0 ? 0 : sample_at(ring, ring_samples, q->bps, (uint64_t)s);
		if (q->invert) x = ~x;
		for (int g = 0; g < 4; g++)
			if (q->groups >> g & 1) out[n++] = (uint8_t)(x >> (8 * g));
		q->sent++;
	}
	return n;
}

/* ---- the sample clock ---- */

void cap_timing(uint32_t divider, uint32_t sys_hz, struct cap_timing *t) {
	memset(t, 0, sizeof *t);
	/* clk_sys cycles per sample, rounded */
	uint64_t c = ((uint64_t)(divider + 1) * sys_hz + SUMP_CLOCK / 2) / SUMP_CLOCK;
	if (c < 1) c = 1;
	t->cycles = (uint32_t)c;
	if (c <= 65536) {
		/* `in pins` every cycle of a state machine at clk_sys / c */
		t->div_int = (uint32_t)c;
		return;
	}
	/* slower than the divider goes: a loop of y + 3 instructions a sample */
	uint64_t per = (c + 65535 - 1) / 65535;
	if (per < 3) per = 3;
	t->slow = 1;
	t->loop = (uint32_t)(per - 3);
	uint64_t d256 = (c * 256 + per / 2) / per;     /* the divider in 1/256ths */
	t->div_int = (uint32_t)(d256 >> 8);
	t->div_frac = (uint32_t)(d256 & 0xFF);
}
