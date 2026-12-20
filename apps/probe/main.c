/*
 * Toolbench probe: a CMSIS-DAP debug probe (SWD) for OpenOCD, probe-rs and
 * pyOCD (docs/probe.md). The loop: USB, the console (ACM0,
 * lib/tbn/tbn_form), the DAP interface's packets (usb.c, dap.c), SWD in
 * PIO (swd.c), the LEDs.
 */

#include <string.h>
#include "pico/stdlib.h"
#include "pico/binary_info.h"
#include "tusb.h"
#include "probe.h"
#include "probe_usb.h"
#include "swd.h"
#include "tbn.h"

/* what Toolbelt's menu (and picotool info) says about it; bottom up (GCC) */
bi_decl(bi_program_description("Debug probe (CMSIS-DAP, SWD) for OpenOCD, probe-rs and pyOCD"));
bi_decl(bi_program_url("https://github.com/machdyne/toolbench (docs/probe.md)"));
bi_decl(bi_program_feature("probe-rs list; openocd -f interface/cmsis-dap.cfg"));
bi_decl(bi_program_feature("Serial port (ACM0): the settings: pins, speed; `idcode`"));
bi_decl(bi_program_feature("CMSIS-DAP v2 (WinUSB: no driver on Windows)"));

static struct probe_cfg cfg;
static struct dap dap;
static struct probe_app app;
static struct tbn_form form;
static char serial[2 * 8 + 1];
static struct dap_io io;
static int led_connected, led_running;

static void led(int pin, int low, int on) {
	if (pin >= 0) gpio_put((uint)pin, low ? !on : on);
}

static void led_init(int pin, int low) {
	if (pin < 0) return;
	gpio_init((uint)pin);
	gpio_set_dir((uint)pin, GPIO_OUT);
	led(pin, low, 0);
}

static void host_status(void *ctx, int which, int on) {
	(void)ctx;
	if (which == 0) led_connected = on; else led_running = on;
}

/* the console's `idcode`: a line reset, JTAG to SWD, a line reset, DPIDR */
static int idcode(uint32_t *v) {
	if (dap.st.connected) return -1;
	static const uint8_t reset[7] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
	static const uint8_t jtag2swd[2] = { 0x9E, 0xE7 };
	static const uint8_t idle[1] = { 0 };
	swd_io.connect(NULL, 1);
	swd_io.seq_out(NULL, reset, 51);
	swd_io.seq_out(NULL, jtag2swd, 16);
	swd_io.seq_out(NULL, reset, 51);
	swd_io.seq_out(NULL, idle, 8);
	int ack = swd_io.transfer(NULL, 0x02, v);         /* DP read, A 0: DPIDR */
	swd_io.connect(NULL, 0);
	return ack == DAP_ACK_OK ? 0 : ack;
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
	if (probe_check(&cfg, why, sizeof why)) return;
	swd_init((int)cfg.swclk, (int)cfg.swdio, (int)cfg.nreset, (uint32_t)cfg.khz * 1000);
	dap.st.connected = 0;
}

static void act(enum tbn_act a) {
	switch (a) {
	case TBN_ACT_NONE: break;
	case TBN_ACT_APPLY: apply(); tbn_form_changed(&form); break;
	case TBN_ACT_SAVE:
		if (tbn_store_save(PROBE_MAGIC, &cfg, sizeof cfg))
			tbn_form_message(&form, "Kept: these settings come back at the next start.", 0);
		else
			tbn_form_message(&form, "Error: the settings could not be written to the flash.", 1);
		break;
	case TBN_ACT_LOAD:
		if (!tbn_store_load(PROBE_MAGIC, &cfg, sizeof cfg) || !probe_cfg_valid(&cfg)) probe_cfg_defaults(&cfg);
		apply();
		tbn_form_changed(&form);
		tbn_form_message(&form, "Back to the kept settings.", 0);
		break;
	case TBN_ACT_DEFAULTS: {
		uint8_t ui = cfg.ui, theme = cfg.theme;
		probe_cfg_defaults(&cfg);
		cfg.ui = ui;
		cfg.theme = theme;
		apply();
		tbn_form_changed(&form);
		tbn_form_message(&form, "The board's defaults (S keeps them).", 0);
		break;
	}
	case TBN_ACT_TOOLBELT:
	case TBN_ACT_BOOTLOADER:
		swd_io.connect(NULL, 0);
		tbn_form_leave(&form);
		console_out(NULL, a == TBN_ACT_TOOLBELT ? "Toolbench probe: back to Toolbelt\r\n" : "Toolbench probe: the bootloader\r\n");
		for (int k = 0; k < 20; k++) { tud_task(); sleep_ms(5); }
		if (a == TBN_ACT_TOOLBELT) tbn_back_to_toolbelt();
		tbn_bootloader();
		break;
	}
}

int main(void) {
	led_init(TBN_LED_RUN, TBN_LED_RUN_ACTIVE_LOW);
	led_init(TBN_LED_ACT, TBN_LED_ACT_ACTIVE_LOW);
	led(TBN_LED_RUN, TBN_LED_RUN_ACTIVE_LOW, 1);

	if (!tbn_store_load(PROBE_MAGIC, &cfg, sizeof cfg) || !probe_cfg_valid(&cfg)) probe_cfg_defaults(&cfg);
	probe_console_bind(&cfg, TBN_VERSION);
	probe_serial(serial, sizeof serial);
	io = swd_io;
	io.led = host_status;
	dap_init(&dap, &io, serial, "Toolbench probe CMSIS-DAP", TBN_VERSION);
	app = (struct probe_app){ &cfg, &dap.st, 0, idcode, "" };
	apply();
	tbn_form_init(&form, &probe_tool, &app, &cfg.ui, &cfg.theme, tbn_toolbelt_present(), console_out, NULL);
	tusb_init();

	int connected = 0, was_connected = 0;
	uint32_t last = to_ms_since_boot(get_absolute_time()), shown = 0, cmds_shown = 0, last_busy = 0;
	static uint8_t in[DAP_PACKET], out[DAP_PACKET];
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
		/* CMSIS-DAP: a packet in, a packet out */
		for (int k = 0; k < 4 && probe_usb_can_respond(); k++) {
			int n = probe_usb_command(in);
			if (n < 0) break;
			int r = dap_command(&dap, in, n, out);
			if (r > 0) probe_usb_respond(out, r);
			last_busy = now;
		}
		/* the status: while the debugger works, three times a second */
		int busy = now - last_busy < 400;
		if (busy != app.busy || dap.st.connected != was_connected || (dap.st.commands != cmds_shown && now - shown >= 300)) {
			app.busy = busy;
			was_connected = dap.st.connected;
			cmds_shown = dap.st.commands;
			shown = now;
			tbn_form_status(&form);
		}
		led(TBN_LED_ACT, TBN_LED_ACT_ACTIVE_LOW, busy || led_running);
	}
}
