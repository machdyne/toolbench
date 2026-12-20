/*
 * Toolbench bridge: the UART ports on the hardware (port.h).
 *
 * A port runs on a hardware UART (its pins) or on two PIO state machines
 * (any pins: bridge.pio). Received bytes go from an interrupt into a ring;
 * port_pump moves them to the port's USB serial port, and what the computer
 * sends to the UART. Flow control: the UART's own on its CTS/RTS pins, else
 * in software here (RTS low while there is room, data sent while CTS is
 * low).
 */

#include <string.h>
#include "pico/stdlib.h"
#include "hardware/pio.h"
#include "hardware/uart.h"
#include "hardware/clocks.h"
#include "hardware/irq.h"
#include "tusb.h"
#include "port.h"
#include "bridge.pio.h"

#define RING 4096               /* bytes from the wire, waiting for USB */
#define RTS_OFF (RING - 256)    /* software flow control: stop above this */
#define RTS_ON (RING / 2)       /* and go on below this */

struct port {
	struct br_port p;
	struct br_plan q;
	int running;
	uart_inst_t *uart;
	PIO pio;
	uint8_t ring[RING];
	volatile uint32_t head, tail;   /* head: the interrupt's; tail: port_pump's */
	uint8_t out[64];        /* from USB, not yet sent */
	int nout, iout;
	int sw_rts, sw_cts;     /* flow control in software */
	int host_rts, host_dtr;
	int brk;
	uint32_t brk_until;
};

static struct port ports[BR_PORTS];
struct br_stats port_stats[BR_PORTS];
static uint32_t prog_tx[2], prog_rx[2];
static volatile int activity;

static PIO pio_n(int n) { return n ? pio1 : pio0; }

int port_activity(void) {
	int a = activity;
	activity = 0;
	return a;
}

/* ---- receiving (interrupts) ---- */

static void put(struct port *s, int i, int b) {
	if (b < 0) { port_stats[i].errors++; return; }
	uint32_t h = s->head;
	if (h - s->tail >= RING) { port_stats[i].errors++; return; }    /* overrun */
	s->ring[h % RING] = (uint8_t)b;
	s->head = h + 1;
	port_stats[i].in++;
	if (s->sw_rts && s->head - s->tail > RTS_OFF) gpio_put((uint)s->p.rts, 1);
}

static void uart_isr(uart_inst_t *u) {
	for (int i = 0; i < BR_PORTS; i++) {
		struct port *s = &ports[i];
		if (!s->running || s->uart != u) continue;
		while (uart_is_readable(u)) {
			uint32_t dr = uart_get_hw(u)->dr;
			put(s, i, dr & 0xF00 ? -1 : (int)(dr & 0xFF));     /* FE, PE, BE, OE */
		}
	}
}
static void uart0_isr(void) { uart_isr(uart0); }
static void uart1_isr(void) { uart_isr(uart1); }

static void pio_rx_isr(int n) {
	PIO pio = pio_n(n);
	for (int i = 0; i < BR_PORTS; i++) {
		struct port *s = &ports[i];
		if (!s->running || s->q.engine != BR_ENG_PIO || s->q.pio != n || s->q.sm_rx < 0) continue;
		while (!pio_sm_is_rx_fifo_empty(pio, (uint)s->q.sm_rx))
			put(s, i, br_frame_rx(&s->p, pio_sm_get(pio, (uint)s->q.sm_rx)));
	}
}
static void pio0_isr(void) { pio_rx_isr(0); }
static void pio1_isr(void) { pio_rx_isr(1); }

void port_init(void) {
	for (int n = 0; n < 2; n++) {
		prog_tx[n] = pio_add_program(pio_n(n), &br_tx_program);
		prog_rx[n] = pio_add_program(pio_n(n), &br_rx_program);
	}
	irq_set_exclusive_handler(PIO0_IRQ_0, pio0_isr);
	irq_set_exclusive_handler(PIO1_IRQ_0, pio1_isr);
	irq_set_enabled(PIO0_IRQ_0, true);
	irq_set_enabled(PIO1_IRQ_0, true);
	irq_set_exclusive_handler(UART0_IRQ, uart0_isr);
	irq_set_exclusive_handler(UART1_IRQ, uart1_isr);
	irq_set_enabled(UART0_IRQ, true);
	irq_set_enabled(UART1_IRQ, true);
}

/* ---- starting and stopping ---- */

static void free_pin(int g) {
	if (g == BR_NONE) return;
	gpio_set_function((uint)g, GPIO_FUNC_SIO);
	gpio_set_dir((uint)g, GPIO_IN);
	gpio_disable_pulls((uint)g);
	gpio_set_outover((uint)g, GPIO_OVERRIDE_NORMAL);
}

static void stop(int i) {
	struct port *s = &ports[i];
	if (!s->running) return;
	if (s->q.engine == BR_ENG_PIO) {
		PIO pio = pio_n(s->q.pio);
		for (int k = 0; k < 2; k++) {
			int sm = k ? s->q.sm_rx : s->q.sm_tx;
			if (sm < 0) continue;
			pio_sm_set_enabled(pio, (uint)sm, false);
			pio_set_irq0_source_enabled(pio, (enum pio_interrupt_source)(pis_sm0_rx_fifo_not_empty + sm), false);
			pio_sm_clear_fifos(pio, (uint)sm);
		}
	} else if (s->uart) {
		uart_set_irq_enables(s->uart, false, false);
		uart_deinit(s->uart);
	}
	s->running = 0;         /* after its interrupts are off */
	s->uart = NULL;
	free_pin(s->p.tx); free_pin(s->p.rx); free_pin(s->p.rts); free_pin(s->p.cts); free_pin(s->p.dtr);
}

static float divider(uint32_t baud) {
	return (float)clock_get_hz(clk_sys) / (8.0f * (float)baud);
}

static void start_pio(struct port *s) {
	PIO pio = pio_n(s->q.pio);
	int n = s->q.pio;
	if (s->q.sm_tx >= 0) {
		uint sm = (uint)s->q.sm_tx, tx = (uint)s->p.tx;
		pio_sm_set_pins_with_mask(pio, sm, 1u << tx, 1u << tx);
		pio_sm_set_pindirs_with_mask(pio, sm, 1u << tx, 1u << tx);
		pio_gpio_init(pio, tx);
		pio_sm_config c = br_tx_program_get_default_config(prog_tx[n]);
		sm_config_set_out_shift(&c, true, false, 32);
		sm_config_set_out_pins(&c, tx, 1);
		sm_config_set_sideset_pins(&c, tx);
		sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
		sm_config_set_clkdiv(&c, divider(s->p.baud));
		pio_sm_init(pio, sm, prog_tx[n], &c);
		pio_sm_set_enabled(pio, sm, true);
	}
	if (s->q.sm_rx >= 0) {
		uint sm = (uint)s->q.sm_rx, rx = (uint)s->p.rx;
		pio_sm_set_consecutive_pindirs(pio, sm, rx, 1, false);
		pio_gpio_init(pio, rx);
		gpio_pull_up(rx);
		pio_sm_config c = br_rx_program_get_default_config(prog_rx[n]);
		sm_config_set_in_pins(&c, rx);
		sm_config_set_jmp_pin(&c, rx);
		sm_config_set_in_shift(&c, true, false, 32);
		sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_RX);
		sm_config_set_clkdiv(&c, divider(s->p.baud));
		pio_sm_init(pio, sm, prog_rx[n], &c);
		pio_sm_exec(pio, sm, pio_encode_set(pio_y, (uint)(br_frame_rx_bits(&s->p) - 1)));
		pio_set_irq0_source_enabled(pio, (enum pio_interrupt_source)(pis_sm0_rx_fifo_not_empty + sm), true);
		pio_sm_set_enabled(pio, sm, true);
	}
}

static void start_uart(struct port *s) {
	uart_inst_t *u = s->q.engine == BR_ENG_UART1 ? uart1 : uart0;
	s->uart = u;
	uart_init(u, s->p.baud);
	uart_set_format(u, s->p.bits, s->p.stop,
	                s->p.parity == BR_PAR_ODD ? UART_PARITY_ODD : s->p.parity == BR_PAR_EVEN ? UART_PARITY_EVEN : UART_PARITY_NONE);
	uart_set_fifo_enabled(u, true);
	if (s->p.tx != BR_NONE) gpio_set_function((uint)s->p.tx, GPIO_FUNC_UART);
	if (s->p.rx != BR_NONE) { gpio_set_function((uint)s->p.rx, GPIO_FUNC_UART); gpio_pull_up((uint)s->p.rx); }
	if (s->q.hw_flow) {
		if (s->p.cts != BR_NONE) gpio_set_function((uint)s->p.cts, GPIO_FUNC_UART);
		if (s->p.rts != BR_NONE) gpio_set_function((uint)s->p.rts, GPIO_FUNC_UART);
		uart_set_hw_flow(u, s->p.cts != BR_NONE, s->p.rts != BR_NONE);
	} else {
		uart_set_hw_flow(u, false, false);
	}
	uart_set_irq_enables(u, true, false);
}

static void out_pin(int g, int v) {
	if (g == BR_NONE) return;
	gpio_init((uint)g);
	gpio_put((uint)g, v);
	gpio_set_dir((uint)g, GPIO_OUT);
}

void port_set(int i, const struct br_port *p, const struct br_plan *q) {
	struct port *s = &ports[i];
	stop(i);
	s->p = *p;
	s->q = *q;
	s->head = s->tail = 0;
	s->nout = s->iout = 0;
	s->brk = 0;
	if (q->engine == BR_ENG_OFF) return;
	int hw_flow = q->engine != BR_ENG_PIO && q->hw_flow;
	s->sw_rts = p->flow && !hw_flow && p->rts != BR_NONE;
	s->sw_cts = p->flow && !hw_flow && p->cts != BR_NONE;
	/* RTS: flow control's, or (none) the computer's RTS; DTR: the computer's; low: asserted */
	if (s->sw_rts) out_pin(p->rts, 0);
	else if (!p->flow) out_pin(p->rts, !s->host_rts);
	out_pin(p->dtr, !s->host_dtr);
	if (s->sw_cts || (!p->flow && p->cts != BR_NONE)) { gpio_init((uint)p->cts); gpio_pull_up((uint)p->cts); }
	/* running before its interrupts can fire: they ignore a port that is not */
	s->running = 1;
	if (q->engine == BR_ENG_PIO) start_pio(s);
	else start_uart(s);
}

void port_lines(int i, int dtr, int rts) {
	struct port *s = &ports[i];
	s->host_dtr = dtr;
	s->host_rts = rts;
	if (!s->running) return;
	if (s->p.dtr != BR_NONE) gpio_put((uint)s->p.dtr, !dtr);
	if (!s->p.flow && s->p.rts != BR_NONE) gpio_put((uint)s->p.rts, !rts);
}

static void set_break(struct port *s, int on) {
	if (s->p.tx == BR_NONE) return;
	if (s->q.engine != BR_ENG_PIO) { uart_set_break(s->uart, on); return; }
	if (on) {
		gpio_put((uint)s->p.tx, 0);
		gpio_set_dir((uint)s->p.tx, GPIO_OUT);
		gpio_set_function((uint)s->p.tx, GPIO_FUNC_SIO);
	} else {
		pio_gpio_init(pio_n(s->q.pio), (uint)s->p.tx);
	}
}

void port_break(int i, uint16_t ms, uint32_t now) {
	struct port *s = &ports[i];
	if (!s->running) return;
	if (ms == 0) { if (s->brk) set_break(s, 0); s->brk = 0; return; }
	if (!s->brk) set_break(s, 1);
	s->brk = ms == 0xFFFF ? 2 : 1;
	s->brk_until = now + ms;
}

/* ---- moving data ---- */

static int can_send(struct port *s) {
	if (s->brk) return 0;
	if (s->sw_cts && gpio_get((uint)s->p.cts)) return 0;
	if (s->q.engine == BR_ENG_PIO) return !pio_sm_is_tx_fifo_full(pio_n(s->q.pio), (uint)s->q.sm_tx);
	return uart_is_writable(s->uart);
}

static void send(struct port *s, uint8_t b) {
	if (s->q.engine == BR_ENG_PIO) pio_sm_put(pio_n(s->q.pio), (uint)s->q.sm_tx, br_frame_tx(&s->p, b));
	else uart_get_hw(s->uart)->dr = b;
}

void port_pump(int i, uint32_t now) {
	struct port *s = &ports[i];
	uint8_t itf = (uint8_t)(i + 1);
	if (!s->running) {
		/* a port that is off: what the computer sends goes nowhere */
		while (tud_cdc_n_available(itf)) { uint8_t b[64]; tud_cdc_n_read(itf, b, sizeof b); }
		return;
	}
	if (s->brk == 1 && (int32_t)(now - s->brk_until) >= 0) { set_break(s, 0); s->brk = 0; }
	/* the computer to the wire */
	if (s->p.tx == BR_NONE) {
		while (tud_cdc_n_available(itf)) { uint8_t b[64]; tud_cdc_n_read(itf, b, sizeof b); }
	} else {
		for (;;) {
			if (s->iout == s->nout) {
				s->iout = 0;
				s->nout = (int)tud_cdc_n_read(itf, s->out, sizeof s->out);
				if (!s->nout) break;
			}
			if (!can_send(s)) break;
			send(s, s->out[s->iout++]);
			port_stats[i].out++;
			activity = 1;
		}
	}
	/* the wire to the computer */
	uint32_t n = s->head - s->tail;
	if (n) {
		uint32_t room = tud_cdc_n_write_available(itf);
		uint32_t moved = 0;
		while (n && room) {
			uint32_t at = s->tail % RING, chunk = RING - at;
			if (chunk > n) chunk = n;
			if (chunk > room) chunk = room;
			chunk = tud_cdc_n_write(itf, &s->ring[at], chunk);
			if (!chunk) break;
			s->tail += chunk;
			n -= chunk; room -= chunk; moved += chunk;
		}
		if (moved) { tud_cdc_n_write_flush(itf); activity = 1; }
	}
	if (s->sw_rts && s->head - s->tail < RTS_ON) gpio_put((uint)s->p.rts, 0);
}
