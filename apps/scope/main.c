/*
 * Toolbench scope: the ADC as a slow oscilloscope (docs/scope.md). The loop:
 * USB, the console (ACM0, lib/tbn/tbn_form: the settings, a small plot,
 * W the big one), a capture at a time (the ADC's FIFO to memory by DMA),
 * the trigger, the samples as text on ACM1, the LEDs.
 */

#include <string.h>
#include <stdio.h>
#include "pico/stdlib.h"
#include "pico/binary_info.h"
#include "hardware/adc.h"
#include "hardware/dma.h"
#include "tusb.h"
#include "scope.h"
#include "tbn.h"

/* what Toolbelt's menu (and picotool info) says about it; bottom up (GCC) */
bi_decl(bi_program_description("Oscilloscope (the ADC): 0 to 3.3 V, up to 500 kS/s, on the console"));
bi_decl(bi_program_url("https://github.com/machdyne/toolbench (docs/scope.md)"));
bi_decl(bi_program_feature("Second serial port (ACM1): each capture as text (mV a line)"));
bi_decl(bi_program_feature("First serial port (ACM0): the settings and the waveform; W: big"));

#define DATA_ITF 1
#define HYST 80                 /* raw counts: about 65 mV */

int scope_level_raw(const struct scope_cfg *c);

static struct scope_cfg cfg;
static struct scope_app app;
static struct tbn_form form;
static uint16_t taken[SCOPE_TAKEN], shown[SCOPE_SHOWN], sending[SCOPE_SHOWN];
static int dma = -1, capturing;
static uint32_t last_trig_ms;

/* ---- a capture ---- */

static void capture_start(void) {
	char why[100];
	if (cfg.hold || scope_check(&cfg, why, sizeof why)) return;
	adc_run(false);
	adc_fifo_drain();
	adc_gpio_init(26u + (uint)cfg.input);
	adc_select_input((uint)cfg.input);
	adc_set_clkdiv(48000000.0f / (float)scope_rate_hz((int)cfg.rate) - 1.0f);
	dma_channel_config d = dma_channel_get_default_config((uint)dma);
	channel_config_set_transfer_data_size(&d, DMA_SIZE_16);
	channel_config_set_read_increment(&d, false);
	channel_config_set_write_increment(&d, true);
	channel_config_set_dreq(&d, DREQ_ADC);
	dma_channel_configure((uint)dma, &d, taken, &adc_hw->fifo, SCOPE_TAKEN, true);
	adc_run(true);
	capturing = 1;
}

static void capture_stop(void) {
	adc_run(false);
	if (capturing) dma_channel_abort((uint)dma);
	adc_fifo_drain();
	capturing = 0;
}

/* a capture is in: 1 if it is shown */
static int capture_done(uint32_t now) {
	adc_run(false);
	adc_fifo_drain();
	capturing = 0;
	int start = 0, trig = -1;
	if (cfg.trig != SCOPE_TRIG_NONE) {
		/* a quarter of the screen before the trigger */
		trig = scope_trigger(taken, SCOPE_SHOWN / 4, SCOPE_TAKEN - SCOPE_SHOWN * 3 / 4, scope_level_raw(&cfg), HYST,
		                     cfg.trig != SCOPE_TRIG_FALLING);
		if (trig >= 0) { start = trig - SCOPE_SHOWN / 4; last_trig_ms = now; }
	}
	app.v.waiting = cfg.trig != SCOPE_TRIG_NONE && trig < 0;
	if (trig < 0 && (cfg.trig == SCOPE_TRIG_RISING || cfg.trig == SCOPE_TRIG_FALLING) && app.v.s) return 0;
	memcpy(shown, taken + start, sizeof shown);
	app.v.s = shown;
	app.v.triggered = trig >= 0;
	app.v.frames++;
	scope_measure(shown, SCOPE_SHOWN, scope_rate_hz((int)cfg.rate), &app.v.m);
	return 1;
}

/* ---- the samples as text, on ACM1 ---- */

static int text_at = -1;        /* the next sample to send; -1: the header; -2: idle */

static void text_start(void) {
	memcpy(sending, shown, sizeof sending);
	text_at = -1;
}

static void text_pump(void) {
	if (text_at == -2) return;
	if (!tud_cdc_n_connected(DATA_ITF)) { text_at = -2; return; }
	char b[64];
	for (;;) {
		uint32_t room = tud_cdc_n_write_available(DATA_ITF);
		if (room < sizeof b) break;
		int n;
		if (text_at == -1) n = scope_text_header(&app, b, sizeof b);
		else n = snprintf(b, sizeof b, "%d\r\n", scope_mv(sending[text_at]));
		tud_cdc_n_write(DATA_ITF, b, (uint32_t)n);
		if (++text_at == SCOPE_SHOWN) { text_at = -2; break; }
	}
	tud_cdc_n_write_flush(DATA_ITF);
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

static void show(void) {
	app.braille = form.t.ui == TBUI_FULL && form.t.utf8;
	if (tbn_form_page_shown(&form, app.page)) {
		scope_page(&app);
		tbn_form_page_changed(&form);
	} else {
		tbn_form_status(&form);
	}
}

static void act(enum tbn_act a) {
	switch (a) {
	case TBN_ACT_NONE: break;
	case TBN_ACT_APPLY:
		capture_stop();
		app.v.s = NULL;
		app.v.waiting = 0;
		tbn_form_changed(&form);
		break;
	case TBN_ACT_SAVE:
		if (tbn_store_save(SCOPE_MAGIC, &cfg, sizeof cfg))
			tbn_form_message(&form, "Kept: these settings come back at the next start.", 0);
		else
			tbn_form_message(&form, "Error: the settings could not be written to the flash.", 1);
		break;
	case TBN_ACT_LOAD:
		if (!tbn_store_load(SCOPE_MAGIC, &cfg, sizeof cfg) || !scope_cfg_valid(&cfg)) scope_cfg_defaults(&cfg);
		capture_stop();
		tbn_form_changed(&form);
		tbn_form_message(&form, "Back to the kept settings.", 0);
		break;
	case TBN_ACT_DEFAULTS: {
		uint8_t ui = cfg.ui, theme = cfg.theme;
		scope_cfg_defaults(&cfg);
		cfg.ui = ui;
		cfg.theme = theme;
		capture_stop();
		tbn_form_changed(&form);
		tbn_form_message(&form, "The board's defaults (S keeps them).", 0);
		break;
	}
	case TBN_ACT_TOOLBELT:
	case TBN_ACT_BOOTLOADER:
		capture_stop();
		tbn_form_leave(&form);
		console_out(NULL, a == TBN_ACT_TOOLBELT ? "Toolbench scope: back to Toolbelt\r\n" : "Toolbench scope: the bootloader\r\n");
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

	if (!tbn_store_load(SCOPE_MAGIC, &cfg, sizeof cfg) || !scope_cfg_valid(&cfg)) scope_cfg_defaults(&cfg);
	scope_console_bind(&cfg, TBN_VERSION);
	app.cfg = &cfg;
	adc_init();
	adc_fifo_setup(true, true, 1, false, false);
	dma = dma_claim_unused_channel(true);
	tbn_form_init(&form, &scope_tool, &app, &cfg.ui, &cfg.theme, tbn_toolbelt_present(), console_out, NULL);
	tusb_init();

	int connected = 0, data_was = 0;
	uint32_t last = to_ms_since_boot(get_absolute_time()), shown_ms = 0;
	int fresh = 0;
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
		while (tud_cdc_n_available(DATA_ITF)) { char b[32]; tud_cdc_n_read(DATA_ITF, b, sizeof b); }
		/* the captures */
		if (!capturing && !cfg.hold) capture_start();
		if (capturing && !dma_channel_is_busy((uint)dma)) {
			if (capture_done(now)) {
				fresh = 1;
				int d = tud_cdc_n_connected(DATA_ITF);
				if (d && text_at == -2) text_start();
			}
			if (!cfg.hold) capture_start();
		}
		int d = tud_cdc_n_connected(DATA_ITF);
		if (d && !data_was) text_at = -2;
		data_was = d;
		text_pump();
		/* the screen: five times a second at most */
		if ((fresh || (app.v.waiting && now - shown_ms >= 1000)) && now - shown_ms >= 200) {
			fresh = 0;
			shown_ms = now;
			show();
		}
		led(TBN_LED_ACT, TBN_LED_ACT_ACTIVE_LOW, capturing && (now / 100) % 2 && !app.v.waiting);
	}
}
