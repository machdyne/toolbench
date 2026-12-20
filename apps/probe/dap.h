/*
 * Toolbench probe: ARM's CMSIS-DAP (version 2), SWD only, as OpenOCD,
 * probe-rs and pyOCD speak it (docs/probe.md). No hardware in here: the
 * wire goes through struct dap_io, so the host tests run all of it.
 *
 * A command is a packet: its first byte says which, the response starts
 * with the same byte. The ones answered (else 0xFF, "not supported"):
 *
 *   0x00 Info          0x01 HostStatus     0x02 Connect     0x03 Disconnect
 *   0x04 TransferConfigure                 0x05 Transfer    0x06 TransferBlock
 *   0x07 TransferAbort 0x08 WriteABORT     0x09 Delay       0x0A ResetTarget
 *   0x10 SWJ_Pins      0x11 SWJ_Clock      0x12 SWJ_Sequence
 *   0x13 SWD_Configure 0x1D SWD_Sequence
 *   0x7E ExecuteCommands, 0x7F QueueCommands (several in one packet)
 *
 * AP reads are posted on SWD (a read returns the one before it): a
 * Transfer's reads are pipelined as the spec says, the last finished by
 * reading DP RDBUFF.
 */

#ifndef DAP_H
#define DAP_H

#include <stdint.h>
#include <stddef.h>

#define DAP_PACKET 64           /* full-speed USB: one bulk packet */
#define DAP_PACKETS 4           /* the host may send this many before reading */

/* SWD acknowledgements */
#define DAP_ACK_OK    1
#define DAP_ACK_WAIT  2
#define DAP_ACK_FAULT 4
#define DAP_ACK_NONE  7         /* nothing answered */
#define DAP_PARITY_ERR 8        /* (in a Transfer's response) */
#define DAP_MISMATCH  16

/* SWJ_Pins' bits */
#define DAP_PIN_SWCLK  0x01
#define DAP_PIN_SWDIO  0x02
#define DAP_PIN_NRESET 0x80

struct dap_io {
	void *ctx;
	/* one SWD transfer: request bits (APnDP 1, RnW 2, A[3:2] 0xC); data in
	 * or out; returns the ACK (and DAP_PARITY_ERR for a bad read) */
	int (*transfer)(void *ctx, uint8_t req, uint32_t *data);
	void (*seq_out)(void *ctx, const uint8_t *bits, int n);         /* SWDIO driven, LSB first */
	void (*seq_in)(void *ctx, uint8_t *bits, int n);
	uint32_t (*clock)(void *ctx, uint32_t hz);                     /* the one it got */
	/* turnaround cycles (1-4), always a data phase, idle cycles after a transfer */
	void (*config)(void *ctx, int turnaround, int data_phase, int idle);
	/* drive the pins in `select` to `out`; returns the pins as read */
	uint8_t (*pins)(void *ctx, uint8_t out, uint8_t select, uint32_t wait_us);
	void (*delay_us)(void *ctx, uint32_t us);
	void (*connect)(void *ctx, int on);                            /* drive SWCLK, SWDIO, or let go */
	void (*led)(void *ctx, int which, int on);                     /* host status: 0 connected, 1 running */
};

struct dap_stats {
	uint32_t commands, transfers, faults, waits, no_acks;
	uint32_t dpidr;         /* the last DPIDR read (DP register 0) */
	int connected;          /* by Connect, until Disconnect */
	uint32_t hz;
};

struct dap {
	const struct dap_io *io;
	const char *serial, *product, *version;
	int idle_cycles, turnaround, data_phase;
	uint16_t wait_retry, match_retry;
	uint32_t match_mask;
	volatile int abort;
	struct dap_stats st;
};

void dap_init(struct dap *d, const struct dap_io *io, const char *serial, const char *product,
              const char *version);
/* one command packet in, its response out (up to DAP_PACKET bytes); returns its length */
int dap_command(struct dap *d, const uint8_t *in, int n, uint8_t *out);
/* how long the command at `in` is, if all of it is there (n bytes), else 0 */
int dap_length(const uint8_t *in, int n);

#endif
