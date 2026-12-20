/*
 * Toolbench capture: a logic analyzer for PulseView and sigrok
 * (docs/capture.md). The loop: USB, the console (ACM0, lib/tbn/tbn_form),
 * SUMP on ACM1 (sump.c), the sampling (cap.c), the LEDs.
 *
 * clk_sys runs at 100 MHz, SUMP's reference clock, so every rate the
 * protocol asks for is a whole number of cycles.
 */

#include <string.h>
#include <stdio.h>
#include "pico/stdlib.h"
#include "pico/binary_info.h"
#include "hardware/clocks.h"
#include "hardware/pwm.h"
#include "tusb.h"
#include "capture.h"
#include "cap.h"
#include "tbn.h"

/* what Toolbelt's menu (and picotool info) says about it; GCC lists one
 * file's features last first, so bottom up; the board file's come after */
bi_decl(bi_program_description("Logic analyzer for PulseView and sigrok: 8 or 16 channels, up to 100 MHz"));
bi_decl(bi_program_url("https://github.com/machdyne/toolbench (docs/capture.md)"));
bi_decl(bi_program_feature("A test signal on any pin: set it on the first serial port"));
bi_decl(bi_program_feature("Second serial port (ACM1): PulseView, \"Openbench Logic Sniffer & SUMP\""));
bi_decl(bi_program_feature("First serial port (ACM0): the settings: channels, pins, pulls"));

#define SUMP_ITF 1

static struct cap_cfg cfg;
static struct cap_app app = { &cfg, { 0 } };
static struct tbn_form form;
static struct sump sump;
static struct sump_send send;
static int sending;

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
			if (time_reached(until)) return;    /* the terminal stopped reading */
		}
	}
	tud_cdc_n_write_flush(0);
}

/* ---- the pins: the channels' pulls, the test signal ---- */

static int test_pin = -1;

static void apply(void) {
	int w = cap_width(&cfg);
	char why[100];
	if (cap_check(&cfg, why, sizeof why)) return;
	for (int g = 0; g < 30; g++) {
		if (tbn_board.reserved >> g & 1 || g == test_pin) continue;
		int ch = g >= cfg.first && g < cfg.first + w;
		if (!ch) continue;
		gpio_init((uint)g);
		gpio_set_dir((uint)g, GPIO_IN);
		gpio_set_input_enabled((uint)g, true);
		gpio_set_pulls((uint)g, cfg.pull == CAP_PULL_UP, cfg.pull == CAP_PULL_DOWN);
	}
	/* the test signal: a square wave from a PWM slice */
	if (test_pin >= 0 && test_pin != cfg.test) {
		pwm_set_enabled(pwm_gpio_to_slice_num((uint)test_pin), false);
		gpio_init((uint)test_pin);
		test_pin = -1;
	}
	if (cfg.test >= 0) {
		uint g = (uint)cfg.test, slice = pwm_gpio_to_slice_num(g);
		uint32_t hz = cap_test_hz(&cfg), sys = clock_get_hz(clk_sys);
		uint32_t div = hz >= 100000 ? 1 : hz >= 10000 ? 10 : 100;
		uint32_t wrap = sys / div / hz - 1;
		pwm_config pc = pwm_get_default_config();
		pwm_config_set_clkdiv_int(&pc, div);
		pwm_config_set_wrap(&pc, (uint16_t)wrap);
		pwm_init(slice, &pc, false);
		pwm_set_gpio_level(g, (uint16_t)((wrap + 1) / 2));
		gpio_set_function(g, GPIO_FUNC_PWM);
		pwm_set_enabled(slice, true);
		test_pin = cfg.test;
	}
}

static void act(enum tbn_act a) {
	switch (a) {
	case TBN_ACT_NONE:
		break;
	case TBN_ACT_APPLY:
		cap_abort();
		sending = 0;
		app.st.state = CAP_IDLE;
		apply();
		tbn_form_changed(&form);
		break;
	case TBN_ACT_SAVE:
		if (tbn_store_save(CAP_MAGIC, &cfg, sizeof cfg))
			tbn_form_message(&form, "Kept: these settings come back at the next start.", 0);
		else
			tbn_form_message(&form, "Error: the settings could not be written to the flash.", 1);
		break;
	case TBN_ACT_LOAD:
		if (!tbn_store_load(CAP_MAGIC, &cfg, sizeof cfg) || !cap_cfg_valid(&cfg)) cap_cfg_defaults(&cfg);
		apply();
		tbn_form_changed(&form);
		tbn_form_message(&form, "Back to the kept settings.", 0);
		break;
	case TBN_ACT_DEFAULTS: {
		uint8_t ui = cfg.ui, theme = cfg.theme;
		cap_cfg_defaults(&cfg);
		cfg.ui = ui;
		cfg.theme = theme;
		apply();
		tbn_form_changed(&form);
		tbn_form_message(&form, "The board's defaults (S keeps them).", 0);
		break;
	}
	case TBN_ACT_TOOLBELT:
	case TBN_ACT_BOOTLOADER:
		cap_abort();
		tbn_form_leave(&form);
		console_out(NULL, a == TBN_ACT_TOOLBELT ? "Toolbench capture: back to Toolbelt\r\n" : "Toolbench capture: the bootloader\r\n");
		for (int k = 0; k < 20; k++) { tud_task(); sleep_ms(5); }
		if (a == TBN_ACT_TOOLBELT) tbn_back_to_toolbelt();
		tbn_bootloader();
		break;
	}
}

/* ---- SUMP on the second serial port ---- */

static void sump_write(const void *p, uint32_t n) {
	tud_cdc_n_write(SUMP_ITF, p, n);
	tud_cdc_n_write_flush(SUMP_ITF);
}

static void run(void) {
	char why[100];
	struct cap_req r;
	if (cap_check(&cfg, why, sizeof why)) return;      /* nothing to capture with: the console says why */
	int groups = cap_width(&cfg) / 8;
	uint32_t g = sump_groups(&sump, groups);
	r.first = (int)cfg.first;
	r.width = (g & 2) ? 16 : 8;
	r.divider = sump.divider;
	r.samples = sump.read;
	r.delay = sump.delay;
	trig_setup(&r.trig, &sump, r.width == 16 ? 0xFFFF : 0xFF);
	cap_arm(&r);
	sending = 0;
	send = (struct sump_send){ .groups = g ? g : 1, .bps = cap_bps(), .invert = (sump.flags & SUMP_FLAG_INVERTED) != 0 };
	app.st = (struct cap_status){ r.trig.n ? CAP_WAITING : CAP_RUNNING, 0, r.delay, cap_rate_hz(),
	                              r.trig.n, 0, -1, 0, app.st.captures };
	app.st.samples = r.samples > cap_ring_samples() ? cap_ring_samples() : r.samples;
	tbn_form_status(&form);
}

static void sump_event(enum sump_ev e) {
	switch (e) {
	case SUMP_RESET:
		cap_abort();
		sending = 0;
		if (app.st.state != CAP_DONE) app.st.state = CAP_IDLE;
		break;
	case SUMP_ID:
		sump_write(SUMP_ID_TEXT, 4);
		break;
	case SUMP_META: {
		uint8_t m[160];
		size_t n = sump_meta(m, sizeof m, "Toolbench capture", TBN_VERSION " (" TBN_BOARD_NAME ")",
		                     (uint32_t)cap_width(&cfg), CAP_BYTES, CAP_MAX_RATE);
		sump_write(m, (uint32_t)n);
		break;
	}
	case SUMP_RUN:
		run();
		break;
	default:
		break;
	}
}

/* the samples back, as fast as USB takes them */
static void pump(void) {
	if (!sending) return;
	uint8_t b[256];
	for (;;) {
		uint32_t room = tud_cdc_n_write_available(SUMP_ITF);
		if (room < 64) break;
		size_t n = sump_emit(&send, cap_buf, cap_ring_samples(), b, room < sizeof b ? room : sizeof b);
		if (!n) {
			sending = 0;
			app.st.state = CAP_DONE;
			tbn_form_status(&form);
			break;
		}
		tud_cdc_n_write(SUMP_ITF, b, (uint32_t)n);
	}
	tud_cdc_n_write_flush(SUMP_ITF);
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
	set_sys_clock_khz(SUMP_CLOCK / 1000, true);
	led_init(TBN_LED_RUN, TBN_LED_RUN_ACTIVE_LOW);
	led_init(TBN_LED_ACT, TBN_LED_ACT_ACTIVE_LOW);
	led(TBN_LED_RUN, TBN_LED_RUN_ACTIVE_LOW, 1);

	if (!tbn_store_load(CAP_MAGIC, &cfg, sizeof cfg) || !cap_cfg_valid(&cfg)) cap_cfg_defaults(&cfg);
	cap_console_bind(&cfg, TBN_VERSION);
	cap_init();
	apply();
	sump_init(&sump);
	tbn_form_init(&form, &cap_tool, &app, &cfg.ui, &cfg.theme, tbn_toolbelt_present(), console_out, NULL);
	tusb_init();

	int connected = 0;
	uint32_t last = to_ms_since_boot(get_absolute_time()), shown = 0;
	enum cap_state was = CAP_IDLE;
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
		/* SUMP */
		while (tud_cdc_n_available(SUMP_ITF)) {
			uint8_t b[64];
			uint32_t n = tud_cdc_n_read(SUMP_ITF, b, sizeof b);
			for (uint32_t k = 0; k < n; k++) sump_event(sump_byte(&sump, b[k]));
		}
		if (cap_busy() && cap_poll()) {
			cap_window(&send.first, &send.count);
			send.sent = 0;
			sending = 1;
			app.st.state = CAP_SENDING;
			app.st.samples = send.count;
			app.st.trigger_at = cap_trigger_at();
			app.st.lost = cap_lost();
			app.st.captures++;
			tbn_form_status(&form);
		}
		if (cap_waiting()) app.st.stage = cap_stage();
		else if (app.st.state == CAP_WAITING && cap_busy()) app.st.state = CAP_FILLING;
		pump();
		/* the status, when it changes (and the stage, twice a second) */
		if (app.st.state != was || (app.st.state == CAP_WAITING && now - shown >= 500)) {
			was = app.st.state;
			shown = now;
			tbn_form_status(&form);
		}
		led(TBN_LED_ACT, TBN_LED_ACT_ACTIVE_LOW, cap_busy() || sending);
	}
}
