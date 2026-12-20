/*
 * Toolbench capture: sampling (cap.c). A PIO state machine reads the
 * channels' pins every sample clock (`in pins, 8` or 16) and DMA writes
 * the samples into memory:
 *
 *   - no trigger: straight into the buffer, as many as asked for;
 *   - a trigger: round and round the buffer (a second DMA channel puts the
 *     first back at the start each time), while cap_poll looks at the
 *     samples as they come for the trigger's stages; then the samples
 *     after it, and stop.
 *
 * One core does everything, between USB's turns: cap_poll looks at up to
 * a few thousand samples each time. At high rates with a trigger it can
 * fall behind; it then skips ahead (a trigger in what it skipped is
 * missed) and the status says so.
 */

#ifndef CAP_H
#define CAP_H

#include <stdint.h>
#include "sump.h"

struct cap_req {
	int first, width;       /* channel 0's GPIO; 8 or 16 channels */
	uint32_t divider;       /* SUMP's: 100 MHz / (divider + 1) */
	uint32_t samples, delay;        /* all of them; how many after the trigger */
	struct trig trig;       /* trig.n == 0: no trigger */
};

void cap_init(void);
/* start a capture; the samples are clamped to what fits */
void cap_arm(struct cap_req *r);
/* keep it going: 1 when the samples are all in (then cap_window) */
int cap_poll(void);
void cap_abort(void);
int cap_busy(void);

/* the result: the samples first .. first + count - 1, in the ring */
extern uint8_t cap_buf[];
uint32_t cap_ring_samples(void);
int cap_bps(void);
void cap_window(int64_t *first, uint32_t *count);
int64_t cap_trigger_at(void);   /* the trigger's sample in the window, or -1 */
uint32_t cap_lost(void);
int cap_stage(void);            /* the stage being waited for */
int cap_waiting(void);          /* 1: armed, before the trigger */
uint32_t cap_rate_hz(void);

#endif
