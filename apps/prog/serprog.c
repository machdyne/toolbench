/*
 * Toolbench prog: flashrom's serprog protocol (serprog.h).
 */

#include <string.h>
#include "serprog.h"

enum { ST_CMD, ST_ARGS, ST_WRITE, ST_READ };

#define C_NOP        0x00
#define C_Q_IFACE    0x01
#define C_Q_CMDMAP   0x02
#define C_Q_PGMNAME  0x03
#define C_Q_SERBUF   0x04
#define C_Q_BUSTYPE  0x05
#define C_Q_WRNMAXLEN 0x08
#define C_SYNCNOP    0x10
#define C_Q_RDNMAXLEN 0x11
#define C_S_BUSTYPE  0x12
#define C_O_SPIOP    0x13
#define C_S_SPI_FREQ 0x14
#define C_S_PIN_STATE 0x15
#define C_S_SPI_CS   0x16

#define BUS_SPI 0x08

static const char name[16] = "Toolbench prog";

/* the arguments each command takes; -1: not a command we have */
static int args(uint8_t c) {
	switch (c) {
	case C_NOP: case C_Q_IFACE: case C_Q_CMDMAP: case C_Q_PGMNAME: case C_Q_SERBUF:
	case C_Q_BUSTYPE: case C_Q_WRNMAXLEN: case C_SYNCNOP: case C_Q_RDNMAXLEN:
		return 0;
	case C_S_BUSTYPE: case C_S_PIN_STATE: case C_S_SPI_CS: return 1;
	case C_S_SPI_FREQ: return 4;
	case C_O_SPIOP: return 6;
	default: return -1;
	}
}

static void put(struct serprog *s, const void *p, int n) {
	const uint8_t *b = p;
	for (int i = 0; i < n && s->qn < (int)sizeof s->q; i++) s->q[(s->qh + s->qn++) % sizeof s->q] = b[i];
}
static void put1(struct serprog *s, uint8_t b) { put(s, &b, 1); }

void sp_init(struct serprog *s, const struct sp_io *io) {
	memset(s, 0, sizeof *s);
	s->io = io;
}

void sp_reset(struct serprog *s) {
	if (s->state == ST_WRITE || s->state == ST_READ) s->io->cs(s->io->ctx, 0);
	s->state = ST_CMD;
	s->narg = s->need = 0;
	s->qn = 0;
}

int sp_busy(const struct serprog *s) { return s->state == ST_WRITE || s->state == ST_READ; }

int sp_wants(const struct serprog *s) { return s->state != ST_READ && s->qn < (int)sizeof s->q - 40; }

static void end_op(struct serprog *s) {
	s->io->cs(s->io->ctx, 0);
	s->state = ST_CMD;
}

/* the write part done: ACK, then the read part (or the end) */
static void written(struct serprog *s) {
	put1(s, SP_ACK);
	s->rdone = 0;
	if (s->rleft) s->state = ST_READ;
	else end_op(s);
}

static void run(struct serprog *s) {
	const uint8_t *a = s->arg;
	uint32_t v;
	switch (s->cmd) {
	case C_NOP: put1(s, SP_ACK); break;
	case C_Q_IFACE: put(s, "\x06\x01\x00", 3); break;
	case C_Q_CMDMAP: {
		uint8_t map[33] = { SP_ACK };
		for (int c = 0; c < 256; c++) if (args((uint8_t)c) >= 0) map[1 + c / 8] |= (uint8_t)(1u << (c % 8));
		put(s, map, 33);
		break;
	}
	case C_Q_PGMNAME: put1(s, SP_ACK); put(s, name, 16); break;
	case C_Q_SERBUF: put(s, "\x06\xff\xff", 3); break;
	case C_Q_BUSTYPE: put1(s, SP_ACK); put1(s, BUS_SPI); break;
	case C_Q_WRNMAXLEN: case C_Q_RDNMAXLEN: put(s, "\x06\x00\x00\x00", 4); break;     /* 0: 2^24 */
	case C_SYNCNOP: put1(s, SP_NAK); put1(s, SP_ACK); break;
	case C_S_BUSTYPE: put1(s, (a[0] & BUS_SPI) && !(a[0] & ~BUS_SPI) ? SP_ACK : SP_NAK); break;
	case C_S_SPI_CS: put1(s, a[0] == 0 ? SP_ACK : SP_NAK); break;
	case C_S_PIN_STATE:
		s->io->pins(s->io->ctx, a[0] != 0);
		s->st.pins = a[0] != 0;
		put1(s, SP_ACK);
		break;
	case C_S_SPI_FREQ:
		v = (uint32_t)a[0] | (uint32_t)a[1] << 8 | (uint32_t)a[2] << 16 | (uint32_t)a[3] << 24;
		if (!v) { put1(s, SP_NAK); break; }
		v = s->io->freq(s->io->ctx, v);
		s->st.hz = v;
		{ uint8_t r[5] = { SP_ACK, (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24) }; put(s, r, 5); }
		break;
	case C_O_SPIOP:
		s->wleft = (uint32_t)a[0] | (uint32_t)a[1] << 8 | (uint32_t)a[2] << 16;
		s->rleft = (uint32_t)a[3] | (uint32_t)a[4] << 8 | (uint32_t)a[5] << 16;
		s->nfirst = 0;
		s->st.ops++;
		s->io->cs(s->io->ctx, 1);
		if (s->wleft) s->state = ST_WRITE;
		else written(s);
		return;
	}
	s->state = ST_CMD;
}

size_t sp_feed(struct serprog *s, const uint8_t *in, size_t n) {
	size_t i = 0;
	while (i < n) {
		switch (s->state) {
		case ST_CMD: {
			/* room for the longest answer (the command map's 33 bytes) first */
			if (s->qn > (int)sizeof s->q - 40) return i;
			uint8_t c = in[i++];
			int k = args(c);
			if (k < 0) { put1(s, SP_NAK); break; }
			s->cmd = c;
			s->narg = 0;
			s->need = k;
			if (k == 0) run(s); else s->state = ST_ARGS;
			break;
		}
		case ST_ARGS:
			s->arg[s->narg++] = in[i++];
			if (s->narg == s->need) run(s);
			break;
		case ST_WRITE: {
			uint32_t k = (uint32_t)(n - i);
			if (k > s->wleft) k = s->wleft;
			for (uint32_t j = 0; j < k && s->nfirst < sizeof s->first; j++) s->first[s->nfirst++] = in[i + j];
			s->io->xfer(s->io->ctx, in + i, NULL, k);
			s->st.written += k;
			i += k;
			s->wleft -= k;
			if (!s->wleft) written(s);
			break;
		}
		case ST_READ:
			return i;       /* the rest waits until the reading is done */
		}
	}
	return i;
}

size_t sp_out(struct serprog *s, uint8_t *out, size_t max) {
	size_t n = 0;
	while (s->qn && n < max) {
		out[n++] = s->q[s->qh];
		s->qh = (s->qh + 1) % (int)sizeof s->q;
		s->qn--;
	}
	if (s->state == ST_READ && !s->qn && n < max) {
		uint32_t k = (uint32_t)(max - n);
		if (k > s->rleft) k = s->rleft;
		s->io->xfer(s->io->ctx, NULL, out + n, k);
		/* a JEDEC ID read: 0x9F, then three bytes */
		if (s->nfirst == 1 && s->first[0] == 0x9F)
			for (uint32_t j = 0; j < k && s->rdone + j < 3; j++) {
				s->st.jedec[s->rdone + j] = out[n + j];
				if (s->rdone + j == 2) s->st.have_jedec = 1;
			}
		s->rdone += k;
		n += k;
		s->rleft -= k;
		s->st.read += k;
		if (!s->rleft) end_op(s);
	}
	return n;
}
