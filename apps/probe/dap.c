/*
 * Toolbench probe: CMSIS-DAP (dap.h).
 */

#include <string.h>
#include "dap.h"

enum {
	ID_INFO = 0x00, ID_HOST_STATUS, ID_CONNECT, ID_DISCONNECT, ID_TRANSFER_CONFIGURE,
	ID_TRANSFER, ID_TRANSFER_BLOCK, ID_TRANSFER_ABORT, ID_WRITE_ABORT, ID_DELAY, ID_RESET_TARGET,
	ID_SWJ_PINS = 0x10, ID_SWJ_CLOCK, ID_SWJ_SEQUENCE, ID_SWD_CONFIGURE,
	ID_SWD_SEQUENCE = 0x1D,
	ID_EXECUTE = 0x7E, ID_QUEUE = 0x7F,
};

#define REQ_APnDP 0x01
#define REQ_RnW   0x02
#define REQ_A32   0x0C
#define REQ_MATCH_VALUE 0x10
#define REQ_MATCH_MASK  0x20

#define DP_RDBUFF 0x0C

void dap_init(struct dap *d, const struct dap_io *io, const char *serial, const char *product,
              const char *version) {
	memset(d, 0, sizeof *d);
	d->io = io;
	d->serial = serial;
	d->product = product;
	d->version = version;
	d->wait_retry = 100;
	d->match_retry = 0;
	d->turnaround = 1;
	d->match_mask = 0xFFFFFFFF;
}

static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }

/* ---- the length of a command, from its bytes ---- */

static int len1(const uint8_t *in, int n) {
	if (n < 1) return 0;
	int need;
	switch (in[0]) {
	case ID_INFO: case ID_CONNECT: case ID_SWD_CONFIGURE: need = 2; break;
	case ID_HOST_STATUS: case ID_DELAY: need = 3; break;
	case ID_DISCONNECT: case ID_TRANSFER_ABORT: case ID_RESET_TARGET: need = 1; break;
	case ID_TRANSFER_CONFIGURE: case ID_WRITE_ABORT: need = 6; break;
	case ID_SWJ_PINS: need = 7; break;
	case ID_SWJ_CLOCK: need = 5; break;
	case ID_SWJ_SEQUENCE: {
		if (n < 2) return 0;
		int bits = in[1] ? in[1] : 256;
		need = 2 + (bits + 7) / 8;
		break;
	}
	case ID_SWD_SEQUENCE: {
		if (n < 2) return 0;
		int at = 2;
		for (int s = 0; s < in[1]; s++) {
			if (at >= n) return 0;
			int info = in[at++], bits = info & 0x3F ? info & 0x3F : 64;
			if (!(info & 0x80)) at += (bits + 7) / 8;
		}
		need = at;
		break;
	}
	case ID_TRANSFER: {
		if (n < 3) return 0;
		int at = 3;
		for (int t = 0; t < in[2]; t++) {
			if (at >= n) return 0;
			uint8_t r = in[at++];
			if (!(r & REQ_RnW) || (r & (REQ_MATCH_VALUE | REQ_MATCH_MASK))) at += 4;
		}
		need = at;
		break;
	}
	case ID_TRANSFER_BLOCK: {
		if (n < 5) return 0;
		int count = in[2] | in[3] << 8;
		need = 5 + ((in[4] & REQ_RnW) ? 0 : 4 * count);
		break;
	}
	case ID_EXECUTE: case ID_QUEUE: {
		if (n < 2) return 0;
		int at = 2;
		for (int c = 0; c < in[1]; c++) {
			int k = len1(in + at, n - at);
			if (!k) return 0;
			at += k;
		}
		need = at;
		break;
	}
	default: need = 1; break;
	}
	return need <= n ? need : 0;
}

int dap_length(const uint8_t *in, int n) { return len1(in, n); }

/* ---- the commands ---- */

static int info(struct dap *d, uint8_t id, uint8_t *o) {
	const char *s = NULL;
	o[0] = ID_INFO;
	switch (id) {
	case 0x01: s = "Machdyne"; break;
	case 0x02: s = d->product; break;
	case 0x03: s = d->serial; break;
	case 0x04: s = "2.1.0"; break;             /* the CMSIS-DAP version it speaks */
	case 0x09: s = d->version; break;          /* the probe's firmware version */
	case 0x05: case 0x06: case 0x07: case 0x08: o[1] = 0; return 2;
	case 0xF0: o[1] = 1; o[2] = 0x01; return 3;                /* SWD (no JTAG, SWO, UART) */
	case 0xF1: o[1] = 1; o[2] = 0x00; return 3;                /* capabilities, second byte */
	case 0xFE: o[1] = 1; o[2] = DAP_PACKETS; return 3;
	case 0xFF: o[1] = 2; o[2] = DAP_PACKET & 0xFF; o[3] = DAP_PACKET >> 8; return 4;
	default: o[1] = 0; return 2;
	}
	int k = s ? (int)strlen(s) + 1 : 0;
	if (k > DAP_PACKET - 2) k = DAP_PACKET - 2;
	o[1] = (uint8_t)k;
	if (k) { memcpy(o + 2, s, (size_t)k - 1); o[1 + k] = 0; }
	return 2 + k;
}

/* one SWD transfer, retried while the target says WAIT */
static int xfer(struct dap *d, uint8_t req, uint32_t *data) {
	int ack;
	unsigned tries = 0;
	do {
		ack = d->io->transfer(d->io->ctx, req & 0x0F, data);
		d->st.transfers++;
		if ((ack & 7) == DAP_ACK_WAIT) d->st.waits++;
	} while ((ack & 7) == DAP_ACK_WAIT && tries++ < d->wait_retry && !d->abort);
	if ((ack & 7) == DAP_ACK_FAULT) d->st.faults++;
	if ((ack & 7) == DAP_ACK_NONE) d->st.no_acks++;
	return ack;
}

/* DAP_Transfer: returns the response's length */
static int transfer(struct dap *d, const uint8_t *in, uint8_t *o) {
	int count = in[2], done = 0, at = 3, out = 3;
	int ack = DAP_ACK_OK;
	int posted = 0;         /* an AP read is under way: its data comes with the next AP read or RDBUFF */
	o[0] = ID_TRANSFER;
	for (; done < count; done++) {
		uint8_t r = in[at++];
		uint32_t v = 0;
		if (r & REQ_RnW) {
			if (r & REQ_MATCH_VALUE) {
				uint32_t want = le32(in + at);
				at += 4;
				/* read until it matches (under the mask), or give up */
				unsigned tries = 0;
				if (posted) { ack = xfer(d, DP_RDBUFF | REQ_RnW, &v); posted = 0; if ((ack & 7) != DAP_ACK_OK) break; }
				for (;;) {
					if (r & REQ_APnDP) {
						ack = xfer(d, r, &v);
						if ((ack & 7) != DAP_ACK_OK) break;
						ack = xfer(d, DP_RDBUFF | REQ_RnW, &v);
					} else {
						ack = xfer(d, r, &v);
					}
					if ((ack & 7) != DAP_ACK_OK) break;
					if ((v & d->match_mask) == want) break;
					if (tries++ >= d->match_retry || d->abort) { ack |= DAP_MISMATCH; break; }
				}
				if (ack != DAP_ACK_OK) break;
				continue;
			}
			if (r & REQ_APnDP) {
				/* posted: start this one; the one before's data comes back now */
				ack = xfer(d, r, &v);
				if ((ack & 7) != DAP_ACK_OK) { posted = 0; break; }
				if (posted) { if (out + 4 > DAP_PACKET) break; put32(o + out, v); out += 4; }
				posted = 1;
			} else {
				if (posted) {
					/* the AP read before: its data, by RDBUFF */
					ack = xfer(d, DP_RDBUFF | REQ_RnW, &v);
					posted = 0;
					if ((ack & 7) != DAP_ACK_OK) break;
					put32(o + out, v); out += 4;
				}
				ack = xfer(d, r, &v);
				if ((ack & 7) != DAP_ACK_OK) break;
				if ((r & REQ_A32) == 0 && !(r & REQ_APnDP)) d->st.dpidr = v;
				if (out + 4 > DAP_PACKET) break;
				put32(o + out, v); out += 4;
			}
		} else {
			if (r & REQ_MATCH_MASK) {
				d->match_mask = le32(in + at);
				at += 4;
				continue;
			}
			if (posted) {
				ack = xfer(d, DP_RDBUFF | REQ_RnW, &v);
				posted = 0;
				if ((ack & 7) != DAP_ACK_OK) break;
				put32(o + out, v); out += 4;
			}
			v = le32(in + at);
			at += 4;
			ack = xfer(d, r, &v);
			if ((ack & 7) != DAP_ACK_OK) break;
		}
	}
	/* the last AP read's data */
	if (posted && (ack & 7) == DAP_ACK_OK) {
		uint32_t v = 0;
		ack = xfer(d, DP_RDBUFF | REQ_RnW, &v);
		if ((ack & 7) == DAP_ACK_OK) { put32(o + out, v); out += 4; }
	}
	/* a count of transfers done counts the posted one as done only with its data */
	o[1] = (uint8_t)done;
	o[2] = (uint8_t)ack;
	return out;
}

static int transfer_block(struct dap *d, const uint8_t *in, uint8_t *o) {
	int count = in[2] | in[3] << 8, done = 0, out = 4;
	uint8_t r = in[4];
	int ack = DAP_ACK_OK;
	o[0] = ID_TRANSFER_BLOCK;
	if (r & REQ_RnW) {
		if ((count * 4 + 4) > DAP_PACKET) count = (DAP_PACKET - 4) / 4;
		uint32_t v;
		if (r & REQ_APnDP) {
			/* posted: one read ahead, RDBUFF for the last */
			if (count) {
				ack = xfer(d, r, &v);
				for (done = 0; done < count && (ack & 7) == DAP_ACK_OK; done++) {
					if (done == count - 1) ack = xfer(d, DP_RDBUFF | REQ_RnW, &v);
					else ack = xfer(d, r, &v);
					if ((ack & 7) == DAP_ACK_OK) { put32(o + out, v); out += 4; }
					else break;
				}
			}
		} else {
			for (; done < count; done++) {
				ack = xfer(d, r, &v);
				if ((ack & 7) != DAP_ACK_OK) break;
				put32(o + out, v); out += 4;
			}
		}
	} else {
		for (; done < count; done++) {
			uint32_t v = le32(in + 5 + 4 * done);
			ack = xfer(d, r, &v);
			if ((ack & 7) != DAP_ACK_OK) break;
		}
	}
	o[1] = (uint8_t)done;
	o[2] = (uint8_t)(done >> 8);
	o[3] = (uint8_t)ack;
	return out;
}

static int one(struct dap *d, const uint8_t *in, int n, uint8_t *o) {
	const struct dap_io *io = d->io;
	int k = len1(in, n);
	if (!k) { o[0] = 0xFF; return 1; }
	d->st.commands++;
	switch (in[0]) {
	case ID_INFO: return info(d, in[1], o);
	case ID_HOST_STATUS:
		if (io->led) io->led(io->ctx, in[1], in[2]);
		o[0] = ID_HOST_STATUS; o[1] = 0; return 2;
	case ID_CONNECT:
		o[0] = ID_CONNECT;
		if (in[1] == 0 || in[1] == 1) {
			io->connect(io->ctx, 1);
			d->st.connected = 1;
			o[1] = 1;                       /* SWD */
		} else {
			o[1] = 0;                       /* no JTAG */
		}
		return 2;
	case ID_DISCONNECT:
		io->connect(io->ctx, 0);
		d->st.connected = 0;
		o[0] = ID_DISCONNECT; o[1] = 0; return 2;
	case ID_TRANSFER_CONFIGURE:
		d->idle_cycles = in[1];
		d->wait_retry = (uint16_t)(in[2] | in[3] << 8);
		d->match_retry = (uint16_t)(in[4] | in[5] << 8);
		io->config(io->ctx, d->turnaround, d->data_phase, d->idle_cycles);
		o[0] = ID_TRANSFER_CONFIGURE; o[1] = 0; return 2;
	case ID_TRANSFER: d->abort = 0; return transfer(d, in, o);
	case ID_TRANSFER_BLOCK: d->abort = 0; return transfer_block(d, in, o);
	case ID_TRANSFER_ABORT: d->abort = 1; return 0;            /* no response */
	case ID_WRITE_ABORT: {
		uint32_t v = le32(in + 2);
		xfer(d, 0x00, &v);              /* DP ABORT: write, A 0 */
		o[0] = ID_WRITE_ABORT; o[1] = 0; return 2;
	}
	case ID_DELAY:
		io->delay_us(io->ctx, (uint32_t)(in[1] | in[2] << 8));
		o[0] = ID_DELAY; o[1] = 0; return 2;
	case ID_RESET_TARGET:
		o[0] = ID_RESET_TARGET; o[1] = 0; o[2] = 0; return 3;     /* no device-specific reset */
	case ID_SWJ_PINS:
		o[0] = ID_SWJ_PINS;
		o[1] = io->pins(io->ctx, in[1], in[2], le32(in + 3));
		return 2;
	case ID_SWJ_CLOCK: {
		uint32_t hz = le32(in + 1);
		o[0] = ID_SWJ_CLOCK;
		if (!hz) { o[1] = 0xFF; return 2; }
		d->st.hz = io->clock(io->ctx, hz);
		o[1] = 0;
		return 2;
	}
	case ID_SWJ_SEQUENCE: {
		int bits = in[1] ? in[1] : 256;
		io->seq_out(io->ctx, in + 2, bits);
		o[0] = ID_SWJ_SEQUENCE; o[1] = 0; return 2;
	}
	case ID_SWD_CONFIGURE:
		d->turnaround = (in[1] & 3) + 1;
		d->data_phase = (in[1] >> 2) & 1;
		io->config(io->ctx, d->turnaround, d->data_phase, d->idle_cycles);
		o[0] = ID_SWD_CONFIGURE; o[1] = 0; return 2;
	case ID_SWD_SEQUENCE: {
		int at = 2, out = 2;
		o[0] = ID_SWD_SEQUENCE; o[1] = 0;
		for (int s = 0; s < in[1]; s++) {
			int info_b = in[at++], bits = info_b & 0x3F ? info_b & 0x3F : 64, bytes = (bits + 7) / 8;
			if (info_b & 0x80) {
				if (out + bytes > DAP_PACKET) { o[1] = 0xFF; break; }
				memset(o + out, 0, (size_t)bytes);
				io->seq_in(io->ctx, o + out, bits);
				out += bytes;
			} else {
				io->seq_out(io->ctx, in + at, bits);
				at += bytes;
			}
		}
		return out;
	}
	case ID_EXECUTE: case ID_QUEUE: {
		int at = 2, out = 2;
		o[0] = ID_EXECUTE; o[1] = in[1];
		for (int c = 0; c < in[1]; c++) {
			uint8_t r[DAP_PACKET];
			int kk = len1(in + at, n - at);
			int m = one(d, in + at, n - at, r);
			if (out + m > DAP_PACKET) { o[1] = (uint8_t)c; break; }
			memcpy(o + out, r, (size_t)m);
			out += m;
			at += kk;
		}
		return out;
	}
	default:
		o[0] = 0xFF;
		return 1;
	}
}

int dap_command(struct dap *d, const uint8_t *in, int n, uint8_t *out) {
	return one(d, in, n, out);
}
