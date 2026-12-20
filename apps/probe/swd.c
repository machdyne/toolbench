/*
 * Toolbench probe: SWD on two pins (swd.pio), and the wire's functions
 * for dap.c (struct dap_io). A transfer, as ADIv5 has it:
 *
 *   request (8 bits out: start, APnDP, RnW, A2, A3, parity, stop, park)
 *   turnaround, ACK (3 bits in)
 *   read:  32 bits and parity in, turnaround
 *   write: turnaround, 32 bits and parity out
 *   idle cycles (SWDIO low), if set
 */

#include "pico/stdlib.h"
#include "hardware/pio.h"
#include "hardware/clocks.h"
#include "swd.h"
#include "dap.h"
#include "swd.pio.h"

#define PIO_SWD pio0
#define SM 0

static int off = -1;            /* the program */
static int clk = -1, dio = -1, rst = -1;
static int trn = 1, data_phase, idle;
static uint32_t div_ = 32;
static int on;

static void bits_out(uint32_t v, int n) {
	pio_sm_put_blocking(PIO_SWD, SM, 1u | (uint32_t)(n - 1) << 1);
	pio_sm_put_blocking(PIO_SWD, SM, v);
	(void)pio_sm_get_blocking(PIO_SWD, SM);
}

static uint32_t bits_in(int n) {
	pio_sm_put_blocking(PIO_SWD, SM, (uint32_t)(n - 1) << 1);
	return pio_sm_get_blocking(PIO_SWD, SM) >> (32 - n);
}

static int parity(uint32_t v) {
	v ^= v >> 16; v ^= v >> 8; v ^= v >> 4; v ^= v >> 2; v ^= v >> 1;
	return (int)(v & 1);
}

static int transfer(void *ctx, uint8_t req, uint32_t *data) {
	(void)ctx;
	if (!on) return DAP_ACK_NONE;
	uint32_t hdr = 1u | (uint32_t)(req & 0x0F) << 1 | (uint32_t)parity(req & 0x0F) << 5 | 1u << 7;
	bits_out(hdr, 8);
	int ack = (int)(bits_in(trn + 3) >> trn) & 7;
	int rnw = (req & 0x02) != 0;
	if (ack == DAP_ACK_OK) {
		if (rnw) {
			uint32_t v = bits_in(32);
			int p = (int)bits_in(1);
			bits_in(trn);
			*data = v;
			if (p != parity(v)) ack |= DAP_PARITY_ERR;
		} else {
			bits_in(trn);
			bits_out(*data, 32);
			bits_out((uint32_t)parity(*data), 1);
		}
		if (idle) bits_out(0, idle > 32 ? 32 : idle);
		return ack;
	}
	if (ack == DAP_ACK_WAIT || ack == DAP_ACK_FAULT) {
		if (data_phase && rnw) bits_in(33);
		bits_in(trn);
		if (data_phase && !rnw) bits_out(0, 32), bits_out(0, 1);
		return ack;
	}
	/* nothing (or nonsense) answered: clock past where the data would be */
	bits_in(trn + 32 + 1);
	return ack ? ack : DAP_ACK_NONE;
}

static void seq_out(void *ctx, const uint8_t *b, int n) {
	(void)ctx;
	if (!on) return;
	for (int at = 0; at < n; at += 32) {
		int k = n - at < 32 ? n - at : 32;
		uint32_t v = 0;
		for (int i = 0; i < k; i++) v |= (uint32_t)((b[(at + i) / 8] >> ((at + i) % 8)) & 1) << i;
		bits_out(v, k);
	}
}

static void seq_in(void *ctx, uint8_t *b, int n) {
	(void)ctx;
	if (!on) return;
	for (int at = 0; at < n; at += 32) {
		int k = n - at < 32 ? n - at : 32;
		uint32_t v = bits_in(k);
		for (int i = 0; i < k; i++) if (v >> i & 1) b[(at + i) / 8] |= (uint8_t)(1u << ((at + i) % 8));
	}
}

static uint32_t clock_hz(void *ctx, uint32_t hz) {
	(void)ctx;
	uint32_t sys = clock_get_hz(clk_sys);
	uint32_t d = (sys / 2 + hz - 1) / hz;      /* the next speed down */
	if (d < 2) d = 2;                           /* at most clk_sys / 4 */
	if (d > 65535) d = 65535;
	div_ = d;
	pio_sm_set_clkdiv_int_frac(PIO_SWD, SM, (uint16_t)d, 0);
	return sys / 2 / d;
}

static void config(void *ctx, int t, int dp, int idl) {
	(void)ctx;
	trn = t;
	data_phase = dp;
	idle = idl;
}

static void connect(void *ctx, int c) {
	(void)ctx;
	if (c == on) return;
	if (c) {
		pio_sm_set_enabled(PIO_SWD, SM, false);
		pio_sm_config cf = probe_swd_program_get_default_config((uint)off);
		sm_config_set_out_pins(&cf, (uint)dio, 1);
		sm_config_set_set_pins(&cf, (uint)dio, 1);
		sm_config_set_in_pins(&cf, (uint)dio);
		sm_config_set_sideset_pins(&cf, (uint)clk);
		sm_config_set_out_shift(&cf, true, false, 32);
		sm_config_set_in_shift(&cf, true, false, 32);
		sm_config_set_clkdiv_int_frac(&cf, (uint16_t)div_, 0);
		pio_sm_set_pins_with_mask(PIO_SWD, SM, 1u << dio, (1u << clk) | (1u << dio));
		pio_sm_set_pindirs_with_mask(PIO_SWD, SM, (1u << clk) | (1u << dio), (1u << clk) | (1u << dio));
		pio_gpio_init(PIO_SWD, (uint)clk);
		pio_gpio_init(PIO_SWD, (uint)dio);
		gpio_pull_up((uint)dio);
		pio_sm_init(PIO_SWD, SM, (uint)off, &cf);
		pio_sm_set_enabled(PIO_SWD, SM, true);
	} else {
		pio_sm_set_enabled(PIO_SWD, SM, false);
		gpio_init((uint)clk);
		gpio_init((uint)dio);
		gpio_pull_up((uint)dio);
	}
	on = c;
}

static uint8_t pins(void *ctx, uint8_t out, uint8_t sel, uint32_t wait_us) {
	(void)ctx;
	/* SWCLK and SWDIO from the CPU for a moment (the state machine is
	 * waiting for its next count: nothing moves under it) */
	if (sel & (DAP_PIN_SWCLK | DAP_PIN_SWDIO)) {
		int g[2] = { clk, dio };
		uint8_t bit[2] = { DAP_PIN_SWCLK, DAP_PIN_SWDIO };
		for (int i = 0; i < 2; i++) {
			if (!(sel & bit[i])) continue;
			gpio_put((uint)g[i], (out & bit[i]) != 0);
			gpio_set_dir((uint)g[i], GPIO_OUT);
			gpio_set_function((uint)g[i], GPIO_FUNC_SIO);
		}
	}
	if (rst >= 0 && (sel & DAP_PIN_NRESET)) {
		/* nRESET: pulled low, or let go (open drain; the target pulls it up) */
		if (out & DAP_PIN_NRESET) gpio_set_dir((uint)rst, GPIO_IN);
		else { gpio_put((uint)rst, 0); gpio_set_dir((uint)rst, GPIO_OUT); }
	}
	if (wait_us) {
		absolute_time_t until = make_timeout_time_us(wait_us > 3000000 ? 3000000 : wait_us);
		while (!time_reached(until)) {
			uint8_t now = (uint8_t)((gpio_get((uint)clk) ? DAP_PIN_SWCLK : 0) | (gpio_get((uint)dio) ? DAP_PIN_SWDIO : 0) |
			                        (rst < 0 || gpio_get((uint)rst) ? DAP_PIN_NRESET : 0));
			if ((now & sel) == (out & sel)) break;
		}
	}
	uint8_t r = (uint8_t)((gpio_get((uint)clk) ? DAP_PIN_SWCLK : 0) | (gpio_get((uint)dio) ? DAP_PIN_SWDIO : 0) |
	                      (rst < 0 || gpio_get((uint)rst) ? DAP_PIN_NRESET : 0));
	if (on && (sel & (DAP_PIN_SWCLK | DAP_PIN_SWDIO))) {
		/* back to the state machine (waiting for its next command) */
		pio_gpio_init(PIO_SWD, (uint)clk);
		pio_gpio_init(PIO_SWD, (uint)dio);
	}
	return r;
}

static void delay(void *ctx, uint32_t us) { (void)ctx; busy_wait_us_32(us); }

const struct dap_io swd_io = { NULL, transfer, seq_out, seq_in, clock_hz, config, pins, delay, connect, NULL };

void swd_init(int swclk, int swdio, int nreset, uint32_t hz) {
	if (off < 0) off = pio_add_program(PIO_SWD, &probe_swd_program);
	if (on) connect(NULL, 0);
	clk = swclk;
	dio = swdio;
	if (rst >= 0) gpio_init((uint)rst);
	rst = nreset;
	if (rst >= 0) { gpio_init((uint)rst); gpio_pull_up((uint)rst); }
	gpio_init((uint)clk);
	gpio_init((uint)dio);
	gpio_pull_up((uint)dio);
	clock_hz(NULL, hz);
}

int swd_connected(void) { return on; }
