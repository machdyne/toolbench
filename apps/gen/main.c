/*
 * Toolbench gen: a signal generator and frequency counter (docs/gen.md).
 * The loop: USB, the console (ACM0, lib/tbn/tbn_form), the counter's
 * gates, the LEDs. The outputs are PWM slices, set when a setting changes.
 *
 * The counter is the PWM slice of its pin (a B input), in turn:
 *   - counting rising edges for the gate's time (the frequency);
 *   - counting clk_sys cycles while the input is high, for 0.1 s (the duty).
 * Its 16-bit counter wraps: an interrupt counts the wraps.
 */

#include <string.h>
#include "pico/stdlib.h"
#include "pico/binary_info.h"
#include "hardware/pwm.h"
#include "hardware/clocks.h"
#include "hardware/irq.h"
#include "tusb.h"
#include "gen.h"
#include "tbn.h"

/* what Toolbelt's menu (and picotool info) says about it; bottom up (GCC) */
bi_decl(bi_program_description("Signal generator and frequency counter: two square waves, any pins"));
bi_decl(bi_program_url("https://github.com/machdyne/toolbench (docs/gen.md)"));
bi_decl(bi_program_feature("Counter: frequency, period, duty, on an odd GPIO"));
bi_decl(bi_program_feature("Outputs: " GEN_RANGE_TEXT ", any duty"));
bi_decl(bi_program_feature("Serial port (ACM0): the settings and the counter's readings"));

static struct gen_cfg cfg;
static struct gen_app app;
static struct tbn_form form;
static int driven[2] = { -1, -1 }, counting = -1;
static volatile uint32_t wraps;

/* ---- the outputs ---- */

static void release(int g) {
	if (g < 0) return;
	pwm_set_enabled(pwm_gpio_to_slice_num((uint)g), false);
	gpio_init((uint)g);
}

static void outputs(void) {
	for (int i = 0; i < 2; i++) { release(driven[i]); driven[i] = -1; }
	for (int i = 0; i < 2; i++) {
		if (!cfg.on[i] || cfg.pin[i] < 0) continue;
		uint g = (uint)cfg.pin[i], s = pwm_gpio_to_slice_num(g);
		struct gen_pwm p;
		gen_pwm_plan(app.sys_hz, (uint32_t)cfg.hz[i], (uint32_t)cfg.duty[i], &p);
		pwm_set_clkdiv_int_frac(s, (uint8_t)(p.div16 >> 4), (uint8_t)(p.div16 & 15));
		pwm_set_clkdiv_mode(s, PWM_DIV_FREE_RUNNING);
		pwm_set_wrap(s, (uint16_t)p.top);
		pwm_set_chan_level(s, pwm_gpio_to_channel(g), (uint16_t)p.level);
		gpio_set_function(g, GPIO_FUNC_PWM);
		pwm_set_enabled(s, true);
		driven[i] = (int)g;
	}
}

/* ---- the counter ---- */

static void wrap_isr(void) {
	if (counting < 0) return;
	uint s = pwm_gpio_to_slice_num((uint)counting);
	if (pwm_get_irq_status_mask() & (1u << s)) {
		pwm_clear_irq(s);
		wraps++;
	}
}

static enum { C_OFF, C_FREQ, C_DUTY } phase;
static uint64_t gate_t0;

static void count_start(int duty) {
	uint s = pwm_gpio_to_slice_num((uint)counting);
	pwm_set_enabled(s, false);
	/* the divider before the mode (rp2040js restarts a stopped counter when
	 * the divider is written; the chip does not mind the order) */
	pwm_set_clkdiv_int_frac(s, 1, 0);
	pwm_set_clkdiv_mode(s, duty ? PWM_DIV_B_HIGH : PWM_DIV_B_RISING);
	pwm_set_wrap(s, 65535);
	pwm_set_counter(s, 0);
	pwm_clear_irq(s);
	wraps = 0;
	gate_t0 = time_us_64();
	pwm_set_enabled(s, true);
	phase = duty ? C_DUTY : C_FREQ;
}

static void counter(void) {
	uint s;
	if (counting >= 0) {
		s = pwm_gpio_to_slice_num((uint)counting);
		pwm_set_enabled(s, false);
		pwm_set_irq_enabled(s, false);
		gpio_init((uint)counting);
		counting = -1;
	}
	phase = C_OFF;
	app.count = (struct gen_count){ 0, 0, -1, 0 };
	char why[100];
	if (cfg.cnt < 0 || gen_check(&cfg, why, sizeof why)) return;
	counting = (int)cfg.cnt;
	s = pwm_gpio_to_slice_num((uint)counting);
	gpio_set_function((uint)counting, GPIO_FUNC_PWM);
	gpio_pull_down((uint)counting);         /* open: no edges, not noise */
	pwm_set_irq_enabled(s, true);
	count_start(0);
}

/* 1 when a reading is new */
static int count_poll(void) {
	if (phase == C_OFF) return 0;
	uint64_t dt = time_us_64() - gate_t0;
	uint32_t gate_us = phase == C_FREQ ? gen_gate_ms(&cfg) * 1000 : 100000;
	if (dt < gate_us) return 0;
	uint s = pwm_gpio_to_slice_num((uint)counting);
	pwm_set_enabled(s, false);
	dt = time_us_64() - gate_t0;
	uint32_t c = pwm_get_counter(s);
	/* a wrap not yet counted (its interrupt is still pending) */
	if (pwm_get_irq_status_mask() & (1u << s)) { pwm_clear_irq(s); wraps++; }
	double n = (double)wraps * 65536.0 + c;
	if (phase == C_FREQ) {
		app.count.hz = n * 1e6 / (double)dt;
		app.count.have = 1;
		app.count.gates++;
		if (app.count.hz >= 0.5) { count_start(1); return 1; }
		app.count.duty = -1;
		count_start(0);
		return 1;
	}
	app.count.duty = 100.0 * n / ((double)app.sys_hz * (double)dt / 1e6);
	if (app.count.duty > 100) app.count.duty = 100;
	count_start(0);
	return 1;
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

static void apply(void) {
	char why[100];
	if (gen_check(&cfg, why, sizeof why)) return;
	if (counting >= 0) { pwm_set_enabled(pwm_gpio_to_slice_num((uint)counting), false); }
	outputs();
	counter();
}

static void act(enum tbn_act a) {
	switch (a) {
	case TBN_ACT_NONE: break;
	case TBN_ACT_APPLY: apply(); tbn_form_changed(&form); break;
	case TBN_ACT_SAVE:
		if (tbn_store_save(GEN_MAGIC, &cfg, sizeof cfg))
			tbn_form_message(&form, "Kept: these settings come back at the next start.", 0);
		else
			tbn_form_message(&form, "Error: the settings could not be written to the flash.", 1);
		break;
	case TBN_ACT_LOAD:
		if (!tbn_store_load(GEN_MAGIC, &cfg, sizeof cfg) || !gen_cfg_valid(&cfg)) gen_cfg_defaults(&cfg);
		apply();
		tbn_form_changed(&form);
		tbn_form_message(&form, "Back to the kept settings.", 0);
		break;
	case TBN_ACT_DEFAULTS: {
		uint8_t ui = cfg.ui, theme = cfg.theme;
		gen_cfg_defaults(&cfg);
		cfg.ui = ui;
		cfg.theme = theme;
		apply();
		tbn_form_changed(&form);
		tbn_form_message(&form, "The board's defaults (S keeps them).", 0);
		break;
	}
	case TBN_ACT_TOOLBELT:
	case TBN_ACT_BOOTLOADER:
		for (int i = 0; i < 2; i++) release(driven[i]);
		tbn_form_leave(&form);
		console_out(NULL, a == TBN_ACT_TOOLBELT ? "Toolbench gen: back to Toolbelt\r\n" : "Toolbench gen: the bootloader\r\n");
		for (int k = 0; k < 20; k++) { tud_task(); sleep_ms(5); }
		if (a == TBN_ACT_TOOLBELT) tbn_back_to_toolbelt();
		tbn_bootloader();
		break;
	}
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

	if (!tbn_store_load(GEN_MAGIC, &cfg, sizeof cfg) || !gen_cfg_valid(&cfg)) gen_cfg_defaults(&cfg);
	gen_console_bind(&cfg, TBN_VERSION);
	app = (struct gen_app){ &cfg, clock_get_hz(clk_sys), { 0, 0, -1, 0 } };
	irq_set_exclusive_handler(PWM_IRQ_WRAP, wrap_isr);
	irq_set_enabled(PWM_IRQ_WRAP, true);
	apply();
	tbn_form_init(&form, &gen_tool, &app, &cfg.ui, &cfg.theme, tbn_toolbelt_present(), console_out, NULL);
	tusb_init();

	int connected = 0;
	uint32_t last = to_ms_since_boot(get_absolute_time()), blink = 0;
	for (;;) {
		tud_task();
		uint32_t now = to_ms_since_boot(get_absolute_time());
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
		if (count_poll()) { tbn_form_status(&form); blink = now; }
		led(TBN_LED_ACT, TBN_LED_ACT_ACTIVE_LOW, now - blink < 50);
	}
}
