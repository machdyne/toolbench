/*
 * Toolbench prog: flashrom's serprog protocol (flashrom -p serprog), for
 * SPI flash. No hardware in here: the SPI goes through the functions in
 * struct sp_io, so the host tests run all of it (docs/prog.md).
 *
 * The computer sends a command byte and its arguments; the board answers
 * ACK (0x06) and the answer's bytes, or NAK (0x15):
 *
 *   0x00 NOP           0x01 interface version   0x02 the command map
 *   0x03 the name      0x04 serial buffer       0x05 bus types (SPI)
 *   0x08 max write     0x10 sync (NAK ACK)      0x11 max read
 *   0x12 set bus type  0x13 an SPI operation    0x14 the SPI clock
 *   0x15 pins on/off   0x16 chip select
 *
 * An SPI operation (0x13): 3 bytes of write length, 3 of read length
 * (least significant first), then the bytes to write. Chip select goes
 * low, the bytes go out, ACK, the bytes read come back, chip select goes
 * high. Both lengths stream: neither has a limit.
 */

#ifndef SERPROG_H
#define SERPROG_H

#include <stdint.h>
#include <stddef.h>

#define SP_ACK 0x06
#define SP_NAK 0x15

struct sp_io {
	void *ctx;
	void (*cs)(void *ctx, int active);              /* chip select: 1 low (active) */
	void (*xfer)(void *ctx, const uint8_t *out, uint8_t *in, uint32_t n);   /* out NULL: 0xFF; in NULL: drop */
	uint32_t (*freq)(void *ctx, uint32_t hz);      /* set the clock; the one it got */
	void (*pins)(void *ctx, int on);                /* drive the pins, or let go of them */
};

struct sp_stats {
	uint32_t ops;           /* SPI operations */
	uint32_t written, read; /* their bytes */
	uint8_t jedec[3];       /* the last JEDEC ID read (0x9F) */
	int have_jedec;
	uint32_t hz;            /* the clock, as last set */
	int pins;               /* driven */
};

struct serprog {
	const struct sp_io *io;
	int state;
	uint8_t cmd, arg[8];
	int narg, need;
	uint32_t wleft, rleft;  /* an SPI operation's bytes still to go */
	uint8_t first[4];       /* its first written bytes (to see a JEDEC ID read) */
	uint32_t nfirst, rdone;
	uint8_t q[64];          /* answers waiting for USB */
	int qh, qn;
	struct sp_stats st;
};

void sp_init(struct serprog *s, const struct sp_io *io);
/* back to waiting for a command (the computer opened the port again) */
void sp_reset(struct serprog *s);
/* 1 if it takes input now (not while bytes it read are going back) */
int sp_wants(const struct serprog *s);
/* take bytes; returns how many it took (fewer if an operation's reading
 * starts partway) */
size_t sp_feed(struct serprog *s, const uint8_t *in, size_t n);
/* the bytes for the computer, up to max; reads more from the chip as
 * room allows */
size_t sp_out(struct serprog *s, uint8_t *out, size_t max);
/* 1 while an SPI operation is under way */
int sp_busy(const struct serprog *s);

#endif
