/*
 * Toolbench prog: an SPI flash programmer for flashrom, through its serprog
 * protocol (docs/prog.md). The loop: USB, the console (ACM0,
 * lib/tbn/tbn_form), serprog on ACM1 (serprog.c), the LEDs. SPI is mode 0
 * in PIO (spi.pio), on any four pins.
 */

#include <string.h>
#include "pico/stdlib.h"
#include "pico/binary_info.h"
#include "hardware/pio.h"
#include "hardware/clocks.h"
#include "tusb.h"
#include "prog.h"
#include "tbn.h"
#include "spi.pio.h"

/* what Toolbelt's menu (and picotool info) says about it; bottom up (GCC) */
bi_decl(bi_program_description("SPI flash programmer for flashrom (serprog), on any pins"));
bi_decl(bi_program_url("https://github.com/machdyne/toolbench (docs/prog.md)"));
bi_decl(bi_program_feature("flashrom -p serprog:dev=/dev/ttyACM1 -r backup.bin"));
bi_decl(bi_program_feature("Second serial port (ACM1): flashrom -p serprog"));
bi_decl(bi_program_feature("First serial port (ACM0): the settings: pins, speed; `id`"));

#define SP_ITF 1
#define PIO_SPI pio0
#define SM 0

static struct prog_cfg cfg;
static struct serprog sp;
static struct prog_app app;
static struct tbn_form form;
static int prog_off = -1, pins_on;
static uint32_t clkdiv = 4;
static uint32_t last_busy;

/* ---- SPI in PIO ---- */

static void spi_release(void) {
	pio_sm_set_enabled(PIO_SPI, SM, false);
	const int32_t pins[4] = { cfg.cs, cfg.sck, cfg.mosi, cfg.miso };
	for (int i = 0; i < 4; i++) {
		gpio_init((uint)pins[i]);
		gpio_set_dir((uint)pins[i], GPIO_IN);
		gpio_disable_pulls((uint)pins[i]);
	}
	gpio_pull_up((uint)cfg.cs);     /* the chip stays deselected */
	pins_on = 0;
}

static void spi_drive(void) {
	if (prog_off < 0) prog_off = pio_add_program(PIO_SPI, &prog_spi_program);
	pio_sm_set_enabled(PIO_SPI, SM, false);
	gpio_init((uint)cfg.cs);
	gpio_put((uint)cfg.cs, 1);
	gpio_set_dir((uint)cfg.cs, GPIO_OUT);
	pio_sm_config c = prog_spi_program_get_default_config((uint)prog_off);
	sm_config_set_out_pins(&c, (uint)cfg.mosi, 1);
	sm_config_set_in_pins(&c, (uint)cfg.miso);
	sm_config_set_sideset_pins(&c, (uint)cfg.sck);
	sm_config_set_out_shift(&c, false, true, 8);
	sm_config_set_in_shift(&c, false, true, 8);
	sm_config_set_clkdiv_int_frac(&c, (uint16_t)clkdiv, 0);
	pio_sm_set_pins_with_mask(PIO_SPI, SM, 0, (1u << cfg.sck) | (1u << cfg.mosi));
	pio_sm_set_pindirs_with_mask(PIO_SPI, SM, (1u << cfg.sck) | (1u << cfg.mosi),
	                             (1u << cfg.sck) | (1u << cfg.mosi) | (1u << cfg.miso));
	pio_gpio_init(PIO_SPI, (uint)cfg.mosi);
	pio_gpio_init(PIO_SPI, (uint)cfg.sck);
	gpio_init((uint)cfg.miso);
	gpio_pull_up((uint)cfg.miso);   /* no chip: 0xFF, not noise */
	pio_sm_init(PIO_SPI, SM, (uint)prog_off, &c);
	pio_sm_set_enabled(PIO_SPI, SM, true);
	pins_on = 1;
}

static void io_pins(void *ctx, int on) {
	(void)ctx;
	if (on && !pins_on) spi_drive();
	else if (!on && pins_on) spi_release();
}

static void io_cs(void *ctx, int active) {
	(void)ctx;
	if (active && !pins_on) spi_drive();
	if (pins_on) gpio_put((uint)cfg.cs, !active);
}

static void io_xfer(void *ctx, const uint8_t *out, uint8_t *in, uint32_t n) {
	(void)ctx;
	io_wo_32 *tx = &PIO_SPI->txf[SM];
	const io_ro_32 *rx = &PIO_SPI->rxf[SM];
	uint32_t t = 0, r = 0;
	while (r < n) {
		if (t < n && t - r < 4 && !pio_sm_is_tx_fifo_full(PIO_SPI, SM)) {
			*tx = (uint32_t)(out ? out[t] : 0xFF) << 24;
			t++;
		}
		if (!pio_sm_is_rx_fifo_empty(PIO_SPI, SM)) {
			uint8_t b = (uint8_t)*rx;
			if (in) in[r] = b;
			r++;
		}
	}
}

static uint32_t io_freq(void *ctx, uint32_t hz) {
	(void)ctx;
	uint32_t sys = clock_get_hz(clk_sys);
	uint32_t d = (sys / 4 + hz - 1) / hz;     /* the next speed down from what was asked */
	if (d < 1) d = 1;
	if (d > 65535) d = 65535;
	clkdiv = d;
	pio_sm_set_clkdiv_int_frac(PIO_SPI, SM, (uint16_t)d, 0);
	return sys / 4 / d;
}

static const struct sp_io io = { NULL, io_cs, io_xfer, io_freq, io_pins };

/* the console's `id` */
static int read_id(uint8_t id[3]) {
	if (sp_busy(&sp)) return -1;
	int was = pins_on;
	if (!was) spi_drive();
	gpio_put((uint)cfg.cs, 0);
	uint8_t cmd = 0x9F;
	io_xfer(NULL, &cmd, NULL, 1);
	io_xfer(NULL, NULL, id, 3);
	gpio_put((uint)cfg.cs, 1);
	if (!was) spi_release();
	return 0;
}

/* ---- the console ---- */

static void console_out(void *ctx, const char *s) {
	(void)ctx;
	if (!tud_cdc_n_connected(0)) return;
	uint32_t len = (uint32_t)strlen(s);
	absolute_time_t until = make_timeout_time_ms(200);
	while (len) {
		uint32_t n = tud_cdc_n_write(0, s, len);
		s += n;
		len -= n;
		if (len) {
			tud_cdc_n_write_flush(0);
			tud_task();
			if (time_reached(until)) return;
		}
	}
	tud_cdc_n_write_flush(0);
}

/* a setting changed: the pins let go, and the clock as set */
static void apply(void) {
	char why[100];
	if (pins_on) spi_release();
	sp_reset(&sp);
	io_freq(NULL, (uint32_t)cfg.khz * 1000);
	if (!prog_check(&cfg, why, sizeof why)) spi_release();
}

static void act(enum tbn_act a) {
	switch (a) {
	case TBN_ACT_NONE: break;
	case TBN_ACT_APPLY: apply(); tbn_form_changed(&form); break;
	case TBN_ACT_SAVE:
		if (tbn_store_save(PROG_MAGIC, &cfg, sizeof cfg))
			tbn_form_message(&form, "Kept: these settings come back at the next start.", 0);
		else
			tbn_form_message(&form, "Error: the settings could not be written to the flash.", 1);
		break;
	case TBN_ACT_LOAD:
		if (pins_on) spi_release();
		if (!tbn_store_load(PROG_MAGIC, &cfg, sizeof cfg) || !prog_cfg_valid(&cfg)) prog_cfg_defaults(&cfg);
		apply();
		tbn_form_changed(&form);
		tbn_form_message(&form, "Back to the kept settings.", 0);
		break;
	case TBN_ACT_DEFAULTS: {
		uint8_t ui = cfg.ui, theme = cfg.theme;
		if (pins_on) spi_release();
		prog_cfg_defaults(&cfg);
		cfg.ui = ui;
		cfg.theme = theme;
		apply();
		tbn_form_changed(&form);
		tbn_form_message(&form, "The board's defaults (S keeps them).", 0);
		break;
	}
	case TBN_ACT_TOOLBELT:
	case TBN_ACT_BOOTLOADER:
		if (pins_on) spi_release();
		tbn_form_leave(&form);
		console_out(NULL, a == TBN_ACT_TOOLBELT ? "Toolbench prog: back to Toolbelt\r\n" : "Toolbench prog: the bootloader\r\n");
		for (int k = 0; k < 20; k++) { tud_task(); sleep_ms(5); }
		if (a == TBN_ACT_TOOLBELT) tbn_back_to_toolbelt();
		tbn_bootloader();
		break;
	}
}

/* flashrom opened or closed its port: start afresh; let go of the pins */
void tud_cdc_line_state_cb(uint8_t itf, bool dtr, bool rts) {
	(void)rts;
	if (itf != SP_ITF) return;
	sp_reset(&sp);
	if (!dtr && pins_on) spi_release();
}

/* ---- LEDs ---- */

static void led(int pin, int low, int on) {
	if (pin >= 0) gpio_put((uint)pin, low ? !on : on);
}

static void led_init(int pin, int low) {
	if (pin < 0) return;
	gpio_init((uint)pin);
	gpio_set_dir((uint)pin, GPIO_OUT);
	led(pin, low, 0);
}

int main(void) {
	led_init(TBN_LED_RUN, TBN_LED_RUN_ACTIVE_LOW);
	led_init(TBN_LED_ACT, TBN_LED_ACT_ACTIVE_LOW);
	led(TBN_LED_RUN, TBN_LED_RUN_ACTIVE_LOW, 1);

	if (!tbn_store_load(PROG_MAGIC, &cfg, sizeof cfg) || !prog_cfg_valid(&cfg)) prog_cfg_defaults(&cfg);
	prog_console_bind(&cfg, TBN_VERSION);
	prog_off = pio_add_program(PIO_SPI, &prog_spi_program);
	sp_init(&sp, &io);
	app = (struct prog_app){ &cfg, &sp.st, 0, read_id, "" };
	apply();
	tbn_form_init(&form, &prog_tool, &app, &cfg.ui, &cfg.theme, tbn_toolbelt_present(), console_out, NULL);
	tusb_init();

	int connected = 0;
	uint32_t last = to_ms_since_boot(get_absolute_time()), shown = 0, ops_shown = 0;
	static uint8_t pend[64];
	uint32_t pend_n = 0, pend_i = 0;
	for (;;) {
		tud_task();
		uint32_t now = to_ms_since_boot(get_absolute_time());
		/* the console */
		int c = tud_cdc_n_connected(0);
		if (c && !connected) tbn_form_terminal(&form);
		connected = c;
		while (tud_cdc_n_available(0)) {
			char b[32];
			uint32_t n = tud_cdc_n_read(0, b, sizeof b);
			for (uint32_t k = 0; k < n; k++) act(tbn_form_key(&form, b[k]));
		}
		act(tbn_form_tick(&form, now - last));
		last = now;
		/* serprog: answers and read bytes out, then commands in, a few rounds */
		for (int round = 0; round < 8; round++) {
			uint32_t room = tud_cdc_n_write_available(SP_ITF);
			if (room) {
				uint8_t b[256];
				size_t n = sp_out(&sp, b, room < sizeof b ? room : sizeof b);
				if (n) { tud_cdc_n_write(SP_ITF, b, (uint32_t)n); tud_cdc_n_write_flush(SP_ITF); }
			}
			if (!sp_wants(&sp)) break;
			if (pend_i == pend_n) { pend_n = tud_cdc_n_read(SP_ITF, pend, sizeof pend); pend_i = 0; }
			if (pend_i == pend_n) break;
			pend_i += (uint32_t)sp_feed(&sp, pend + pend_i, pend_n - pend_i);
		}
		if (sp_busy(&sp) || sp.st.ops != ops_shown) last_busy = now;
		/* the status: while flashrom works, three times a second */
		int busy = now - last_busy < 400;
		if (busy != app.busy || (sp.st.ops != ops_shown && now - shown >= 300)) {
			app.busy = busy;
			ops_shown = sp.st.ops;
			shown = now;
			tbn_form_status(&form);
		}
		led(TBN_LED_ACT, TBN_LED_ACT_ACTIVE_LOW, busy);
	}
}
