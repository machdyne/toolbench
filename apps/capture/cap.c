/*
 * Toolbench capture: sampling with PIO and DMA (cap.h).
 */

#include <string.h>
#include "pico/stdlib.h"
#include "pico/sync.h"
#include "hardware/pio.h"
#include "hardware/dma.h"
#include "hardware/clocks.h"
#include "capture.h"
#include "cap.h"

#define PIO_CAP pio0
#define SM 0
#define CHUNK 4096u             /* samples cap_poll looks at, at most, each time */

uint8_t cap_buf[CAP_BYTES] __attribute__((aligned(4)));

static int dma_data = -1, dma_ctrl = -1;
static uint32_t buf_start;      /* the ring's address, for the control channel to copy */
static volatile uint32_t laps;  /* times the data channel went round the ring */
static int prog_off = -1;
static pio_program_t prog;
static uint16_t instr[3];

static enum { IDLE, RUN, WAIT, FILL, DONE } state;
static struct cap_req req;
static int bps;
static uint32_t ring_samples, ring_words;
static uint64_t scanned, end_at;
static int64_t trigger_at, win_first;
static uint32_t win_count, lost, rate_hz;

static void dma_isr(void) {
	if (dma_hw->ints1 & (1u << dma_data)) {
		dma_hw->ints1 = 1u << dma_data;
		laps++;
	}
}

void cap_init(void) {
	dma_data = dma_claim_unused_channel(true);
	dma_ctrl = dma_claim_unused_channel(true);
	irq_set_exclusive_handler(DMA_IRQ_1, dma_isr);
	irq_set_enabled(DMA_IRQ_1, true);
}

static void stop_hw(void) {
	pio_sm_set_enabled(PIO_CAP, SM, false);
	dma_channel_set_irq1_enabled((uint)dma_data, false);
	/* the control channel first, so it cannot start the data channel again */
	dma_channel_abort((uint)dma_ctrl);
	dma_channel_abort((uint)dma_data);
	dma_hw->ints1 = 1u << dma_data;
	pio_sm_clear_fifos(PIO_CAP, SM);
}

void cap_abort(void) {
	if (state != IDLE && state != DONE) stop_hw();
	state = IDLE;
}

int cap_busy(void) { return state == RUN || state == WAIT || state == FILL; }

/* samples written so far (with a ring: counting every lap) */
static uint64_t written(void) {
	uint32_t s = save_and_disable_interrupts();
	uint32_t l = laps, wa = dma_hw->ch[dma_data].write_addr;
	int pending = (dma_hw->intr >> dma_data) & 1;
	restore_interrupts(s);
	uint32_t off = (wa - buf_start) / 4;
	uint64_t words;
	/* a lap that ended between reading the address and the flag: the
	 * address is from before the wrap (near the ring's end), and the flag
	 * not yet counted for it */
	if (pending && off >= ring_words / 2) pending = 0;
	if (req.trig.n == 0) words = off;
	else if (pending) words = (uint64_t)(l + 1) * ring_words + off % ring_words;
	else words = (uint64_t)l * ring_words + off;
	return words * (uint64_t)(4 / bps);
}

void cap_arm(struct cap_req *r) {
	cap_abort();
	req = *r;
	bps = req.width / 8;
	ring_samples = CAP_BYTES / (uint32_t)bps;
	ring_words = CAP_BYTES / 4;
	uint32_t max = req.trig.n ? ring_samples - CAP_GUARD : ring_samples;
	if (req.samples > max) req.samples = max;
	if (req.samples < 4) req.samples = 4;
	req.samples &= ~3u;
	if (req.delay > req.samples) req.delay = req.samples;
	trigger_at = -1;
	lost = 0;
	laps = 0;
	buf_start = (uint32_t)cap_buf;

	/* the program: a sample every clock of the state machine, or (slow
	 * rates) every y + 3 of its instructions */
	struct cap_timing t;
	uint32_t sys = clock_get_hz(clk_sys);
	cap_timing(req.divider, sys, &t);
	rate_hz = (uint32_t)((uint64_t)sys / t.cycles);
	if (prog_off >= 0) pio_remove_program(PIO_CAP, &prog, (uint)prog_off);
	if (!t.slow) {
		instr[0] = (uint16_t)pio_encode_in(pio_pins, (uint)req.width);
		prog = (pio_program_t){ .instructions = instr, .length = 1, .origin = -1 };
	} else {
		instr[0] = (uint16_t)pio_encode_mov(pio_x, pio_y);
		instr[1] = (uint16_t)pio_encode_jmp_x_dec(1);  /* to itself (pio_add_program adds the offset) */
		instr[2] = (uint16_t)pio_encode_in(pio_pins, (uint)req.width);
		prog = (pio_program_t){ .instructions = instr, .length = 3, .origin = -1 };
	}
	prog_off = pio_add_program(PIO_CAP, &prog);

	pio_sm_config c = pio_get_default_sm_config();
	sm_config_set_wrap(&c, (uint)prog_off, (uint)prog_off + prog.length - 1);
	sm_config_set_in_pins(&c, (uint)req.first);
	sm_config_set_in_shift(&c, true, true, 32);    /* right: the first sample in the low bits */
	sm_config_set_clkdiv_int_frac(&c, (uint16_t)(t.div_int == 65536 ? 0 : t.div_int), (uint8_t)t.div_frac);
	pio_sm_init(PIO_CAP, SM, (uint)prog_off, &c);
	if (t.slow) {
		/* y: the loop's count, through the TX FIFO (not joined yet) */
		pio_sm_put(PIO_CAP, SM, t.loop);
		pio_sm_exec(PIO_CAP, SM, pio_encode_pull(false, true));
		pio_sm_exec(PIO_CAP, SM, pio_encode_mov(pio_y, pio_osr));
	}
	hw_set_bits(&PIO_CAP->sm[SM].shiftctrl, PIO_SM0_SHIFTCTRL_FJOIN_RX_BITS);
	pio_sm_clear_fifos(PIO_CAP, SM);

	/* the data channel: the PIO's samples into the buffer */
	dma_channel_config d = dma_channel_get_default_config((uint)dma_data);
	channel_config_set_transfer_data_size(&d, DMA_SIZE_32);
	channel_config_set_read_increment(&d, false);
	channel_config_set_write_increment(&d, true);
	channel_config_set_dreq(&d, pio_get_dreq(PIO_CAP, SM, false));
	if (req.trig.n) {
		/* round and round: at the end the control channel puts it back at the start */
		channel_config_set_chain_to(&d, (uint)dma_ctrl);
		dma_channel_config k = dma_channel_get_default_config((uint)dma_ctrl);
		channel_config_set_transfer_data_size(&k, DMA_SIZE_32);
		channel_config_set_read_increment(&k, false);
		channel_config_set_write_increment(&k, false);
		dma_channel_configure((uint)dma_ctrl, &k, &dma_hw->ch[dma_data].al2_write_addr_trig, &buf_start, 1, false);
		dma_hw->ints1 = 1u << dma_data;
		dma_channel_set_irq1_enabled((uint)dma_data, true);
		dma_channel_configure((uint)dma_data, &d, cap_buf, &PIO_CAP->rxf[SM], ring_words, true);
		/* nothing counts as the trigger until the samples before it are in */
		scanned = req.samples - req.delay;
		req.trig.at = 0;
		state = WAIT;
	} else {
		dma_channel_configure((uint)dma_data, &d, cap_buf, &PIO_CAP->rxf[SM], req.samples * (uint32_t)bps / 4, true);
		state = RUN;
	}
	pio_sm_set_enabled(PIO_CAP, SM, true);
}

int cap_poll(void) {
	switch (state) {
	case RUN:
		if (dma_channel_is_busy((uint)dma_data)) return 0;
		pio_sm_set_enabled(PIO_CAP, SM, false);
		win_first = 0;
		win_count = req.samples;
		state = DONE;
		return 1;
	case WAIT: {
		uint64_t w = written();
		if (w < scanned) return 0;
		/* fallen behind: skip ahead (a trigger in what is skipped is missed).
		 * A trigger found `lag` samples behind the DMA has its window's start
		 * (samples - delay) before it: the lag stays small enough that the
		 * window is all still in the ring when the capture stops */
		uint32_t lag_max = ring_samples - CAP_GUARD - (req.samples - req.delay);
		if (lag_max < CHUNK) lag_max = CHUNK;   /* a window of nearly the whole ring: `lost` says so */
		if (w - scanned > lag_max) scanned = w - lag_max / 2;
		uint64_t to = w - scanned > CHUNK ? scanned + CHUNK : w;
		int64_t hit = trig_scan(&req.trig, cap_buf, ring_samples, bps, scanned, to);
		if (hit < 0) { scanned = to; return 0; }
		end_at = (uint64_t)hit + req.delay;
		trigger_at = (int64_t)(req.samples - req.delay);
		state = FILL;
		/* the rest of the window within a millisecond (fast rates): wait for
		 * it here, rather than after the rest of the loop (the console can
		 * take longer than the ring lasts at 100 MHz) */
		uint64_t now = written();
		if (end_at > now && (end_at - now) * 1000u <= (uint64_t)rate_hz)
			while (written() < end_at) tight_loop_contents();
	}
		/* fall through */
	case FILL: {
		uint64_t w = written();
		if (w < end_at) return 0;
		stop_hw();
		win_first = (int64_t)end_at - (int64_t)req.samples;
		win_count = req.samples;
		/* stopped late: the oldest of the window may be overwritten */
		if (w > end_at && w - (uint64_t)win_first > ring_samples)
			lost = (uint32_t)(w - (uint64_t)win_first - ring_samples);
		state = DONE;
		return 1;
	}
	default:
		return state == DONE;
	}
}

uint32_t cap_ring_samples(void) { return ring_samples; }
int cap_bps(void) { return bps; }
void cap_window(int64_t *first, uint32_t *count) { *first = win_first; *count = win_count; }
int64_t cap_trigger_at(void) { return trigger_at; }
uint32_t cap_lost(void) { return lost; }
int cap_stage(void) { return req.trig.at; }
int cap_waiting(void) { return state == WAIT; }
uint32_t cap_rate_hz(void) { return rate_hz; }
