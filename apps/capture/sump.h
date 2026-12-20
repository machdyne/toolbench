/*
 * Toolbench capture: the SUMP protocol (the Openbench Logic Sniffer's, as
 * sigrok and PulseView speak it: their "Openbench Logic Sniffer & SUMP
 * compatibles" driver), the trigger, and the samples as they go back. No
 * hardware in here: the host tests run all of it (docs/capture.md).
 *
 * Commands from the computer: one byte (0x00-0x7F), or a byte and four of
 * data, least significant first (0x80-0xFF):
 *
 *   0x00 reset        0x01 run (arm)       0x02 ID ("1ALS")
 *   0x04 metadata     0x11/0x13 XON/XOFF (ignored)
 *   0x80 divider: the sample rate is 100 MHz / (divider + 1)
 *   0x81 counts: bits 0-15 (read count / 4) - 1, bits 16-31 (delay / 4) - 1
 *   0x82 flags: bit 0 demux, 1 filter, 2-5 channel groups off, 6 external
 *        clock, 7 inverted, 8 RLE
 *   0x83 delay count, 0x84 read count (32 bits, (count / 4) - 1: the form
 *        for devices with more than 256K samples)
 *   0xC0 + 4 n: trigger stage n's mask; 0xC1 + 4 n its value; 0xC2 + 4 n
 *        its configuration (bits 16-17 its level, bit 27 "start")
 *
 * The read count is all the samples sent back; the delay, how many of them
 * come after the trigger. The samples go back newest first, each as the
 * bytes of its enabled channel groups (8 channels each).
 */

#ifndef SUMP_H
#define SUMP_H

#include <stdint.h>
#include <stddef.h>

#define SUMP_CLOCK 100000000u           /* the protocol's reference clock */

#define SUMP_FLAG_DEMUX    0x001u
#define SUMP_FLAG_FILTER   0x002u
#define SUMP_FLAG_GROUPS   0x03Cu       /* 1: that group of 8 channels is off */
#define SUMP_FLAG_EXTERNAL 0x040u
#define SUMP_FLAG_INVERTED 0x080u
#define SUMP_FLAG_RLE      0x100u
#define SUMP_START         (1u << 27)

enum sump_ev {
	SUMP_NONE,              /* nothing yet (a long command is still coming) */
	SUMP_RESET,
	SUMP_RUN,
	SUMP_ID,
	SUMP_META,
	SUMP_SET,               /* a setting changed */
	SUMP_OTHER,             /* a command we do not know or ignore */
};

struct sump_stage { uint32_t mask, value, config; };

struct sump {
	uint8_t cmd[5];
	int n;
	uint32_t divider;
	uint32_t read, delay;   /* samples */
	uint32_t flags;
	struct sump_stage stage[4];
};

void sump_init(struct sump *s);
enum sump_ev sump_byte(struct sump *s, uint8_t b);

/* the ID's answer, and the metadata's (returns its length) */
#define SUMP_ID_TEXT "1ALS"
size_t sump_meta(uint8_t *out, size_t max, const char *name, const char *version,
                 uint32_t probes, uint32_t memory_bytes, uint32_t max_rate);

/* the enabled channel groups (bit n: channels 8n to 8n+7), of `groups` */
uint32_t sump_groups(const struct sump *s, int groups);

/* ---- the trigger: up to four stages, one after another ---- */

struct trig {
	int n;                  /* stages in use (0: none, capture at once) */
	uint32_t mask[4], value[4];
	int at;                 /* the stage being waited for */
};

void trig_setup(struct trig *t, const struct sump *s, uint32_t width_mask);
/* look at samples [from, to) (absolute numbers) in a ring of ring_samples
 * samples of bps bytes (1 or 2), the ring's start being sample 0 mod
 * ring_samples; returns the sample at which the last stage matched, or -1 */
int64_t trig_scan(struct trig *t, const uint8_t *ring, uint32_t ring_samples, int bps,
                  uint64_t from, uint64_t to);

/* ---- the samples back to the computer, newest first ---- */

struct sump_send {
	int64_t first;          /* the window: samples first .. first + count - 1 */
	uint32_t count;
	uint32_t sent;          /* how many samples have gone */
	uint32_t groups;        /* the enabled groups: which bytes of a sample go */
	int bps;                /* bytes per sample in the ring (1 or 2) */
	uint8_t invert;
};

/* the next bytes, up to max (whole samples); 0 when all have gone.
 * Samples before 0 (before the capture started) go as 0. */
size_t sump_emit(struct sump_send *q, const uint8_t *ring, uint32_t ring_samples,
                 uint8_t *out, size_t max);

/* ---- the sample clock: PIO timing for a divider ---- */

struct cap_timing {
	uint32_t cycles;        /* clk_sys cycles per sample */
	int slow;               /* 1: the loop program (cycles > 65536) */
	uint32_t loop;          /* slow: its count register (y): a sample every y + 3 instructions */
	uint32_t div_int;       /* the state machine's clock divider: int and 1/256ths */
	uint32_t div_frac;
};

void cap_timing(uint32_t divider, uint32_t sys_hz, struct cap_timing *t);

#endif
