/*
 * Toolbench bridge: USB to UARTs (docs/bridge.md).
 *
 * The loop: USB, the console (menu.c), the ports (port.c), the LEDs. The
 * settings are kept in flash (lib/tbn) and come back at every start.
 */

#include <string.h>
#include <stdio.h>
#include "pico/stdlib.h"
#include "pico/binary_info.h"
#include "tusb.h"
#include "bridge.h"
#include "menu.h"
#include "port.h"
#include "tbn.h"

#ifndef TBN_VERSION
#define TBN_VERSION "dev"
#endif
#ifndef TBN_LED_RUN
#define TBN_LED_RUN -1
#define TBN_LED_RUN_ACTIVE_LOW 0
#endif
#ifndef TBN_LED_ACT
#define TBN_LED_ACT -1
#define TBN_LED_ACT_ACTIVE_LOW 0
#endif

/* what Toolbelt's menu (and picotool info) says about it. GCC lists the
 * features of one file last first, so they are declared bottom up; the
 * board file's (port 1's pins) comes after them. */
bi_decl(bi_program_description("USB to UART bridge: up to 4 serial ports, on any pins"));
bi_decl(bi_program_url("https://github.com/machdyne/toolbench (docs/bridge.md)"));
bi_decl(bi_program_feature("The speed and format follow the program that opens the port"));
bi_decl(bi_program_feature("Serial ports 2 to 5 (ACM1 to ACM4): UART ports 1 to 4"));
bi_decl(bi_program_feature("First serial port (ACM0): the settings: pins, speed, format"));

static struct br_cfg cfg;
static struct br_menu menu;
static struct br_plan running[BR_PORTS];
static struct br_port running_p[BR_PORTS];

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

/* run the ports as the settings say: the ports whose engine or settings
 * changed are stopped first, then started (an engine can move from one
 * port to another) */
static void apply(void) {
	struct br_plan plan[BR_PORTS];
	br_plan(&cfg, &br_board, plan);
	int changed[BR_PORTS];
	for (int i = 0; i < BR_PORTS; i++) {
		changed[i] = memcmp(&plan[i], &running[i], sizeof plan[i]) ||
		             memcmp(&cfg.port[i], &running_p[i], sizeof cfg.port[i]);
		if (changed[i]) {
			struct br_plan off = { .engine = BR_ENG_OFF, .pio = -1, .sm_tx = -1, .sm_rx = -1 };
			port_set(i, &cfg.port[i], &off);
		}
	}
	for (int i = 0; i < BR_PORTS; i++) {
		if (!changed[i]) continue;
		port_set(i, &cfg.port[i], &plan[i]);
		running[i] = plan[i];
		running_p[i] = cfg.port[i];
	}
}

static void act(enum br_act a) {
	switch (a) {
	case BR_ACT_NONE:
		break;
	case BR_ACT_APPLY:
		apply();
		break;
	case BR_ACT_SAVE:
		if (tbn_store_save(BR_MAGIC, &cfg, sizeof cfg))
			br_menu_message(&menu, "Kept: these settings come back at the next start.", 0);
		else
			br_menu_message(&menu, "Error: the settings could not be written to the flash.", 1);
		break;
	case BR_ACT_LOAD:
		if (!tbn_store_load(BR_MAGIC, &cfg, sizeof cfg) || !br_valid(&cfg)) br_defaults(&cfg, &br_board);
		apply();
		br_menu_changed(&menu);
		br_menu_message(&menu, "Back to the kept settings.", 0);
		break;
	case BR_ACT_DEFAULTS: {
		uint8_t ui = cfg.ui, theme = cfg.theme;
		br_defaults(&cfg, &br_board);
		cfg.ui = ui;
		cfg.theme = theme;
		apply();
		br_menu_changed(&menu);
		br_menu_message(&menu, "The board's defaults (S keeps them).", 0);
		break;
	}
	case BR_ACT_TOOLBELT:
	case BR_ACT_BOOTLOADER:
		br_menu_leave(&menu);
		console_out(NULL, a == BR_ACT_TOOLBELT ? "Toolbench bridge: back to Toolbelt\r\n" : "Toolbench bridge: the bootloader\r\n");
		for (int k = 0; k < 20; k++) { tud_task(); sleep_ms(5); }
		if (a == BR_ACT_TOOLBELT) tbn_back_to_toolbelt();
		tbn_bootloader();
		break;
	}
}

/* ---- the computer's side of each port ---- */

void tud_cdc_line_coding_cb(uint8_t itf, cdc_line_coding_t const *lc) {
	if (itf < 1 || itf > BR_PORTS) return;
	struct br_port *p = &cfg.port[itf - 1];
	if (!p->follow) return;
	uint32_t baud = lc->bit_rate;
	if (baud < BR_BAUD_MIN) baud = BR_BAUD_MIN;
	if (baud > BR_BAUD_MAX) baud = BR_BAUD_MAX;
	p->baud = baud;
	if (lc->data_bits >= 5 && lc->data_bits <= 8) p->bits = lc->data_bits;
	p->parity = lc->parity == 1 ? BR_PAR_ODD : lc->parity == 2 ? BR_PAR_EVEN : BR_PAR_NONE;
	p->stop = lc->stop_bits == 0 ? 1 : 2;           /* 1.5 stop bits: 2 */
	apply();
	br_menu_changed(&menu);
}

void tud_cdc_line_state_cb(uint8_t itf, bool dtr, bool rts) {
	if (itf >= 1 && itf <= BR_PORTS) port_lines(itf - 1, dtr, rts);
}

void tud_cdc_send_break_cb(uint8_t itf, uint16_t ms) {
	if (itf >= 1 && itf <= BR_PORTS) port_break(itf - 1, ms, to_ms_since_boot(get_absolute_time()));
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

	if (!tbn_store_load(BR_MAGIC, &cfg, sizeof cfg) || !br_valid(&cfg)) br_defaults(&cfg, &br_board);
	for (int i = 0; i < BR_PORTS; i++) running[i].engine = -1;      /* nothing runs yet */
	port_init();
	apply();
	br_menu_init(&menu, &cfg, &br_board, port_stats, TBN_VERSION, tbn_toolbelt_present(), console_out, NULL);
	tusb_init();

	int connected = 0;
	uint32_t last = to_ms_since_boot(get_absolute_time()), act_until = 0;
	for (;;) {
		tud_task();
		uint32_t now = to_ms_since_boot(get_absolute_time());
		int c = tud_cdc_n_connected(0);
		if (c && !connected) br_menu_terminal(&menu);
		connected = c;
		while (tud_cdc_n_available(0)) {
			char b[32];
			uint32_t n = tud_cdc_n_read(0, b, sizeof b);
			for (uint32_t k = 0; k < n; k++) act(br_menu_key(&menu, b[k]));
		}
		act(br_menu_tick(&menu, now - last));
		last = now;
		for (int i = 0; i < BR_PORTS; i++) port_pump(i, now);
		if (port_activity()) act_until = now + 30;
		int busy = (int32_t)(act_until - now) > 0;
		if (TBN_LED_ACT >= 0) led(TBN_LED_ACT, TBN_LED_ACT_ACTIVE_LOW, busy);
		else led(TBN_LED_RUN, TBN_LED_RUN_ACTIVE_LOW, !busy);
	}
}
