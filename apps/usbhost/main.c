/*
 * Toolbench usbhost: the USB-A port as a USB host (docs/usbhost.md).
 *
 * Two cores, two USB stacks (TinyUSB, both):
 *   - core 0: the RP2040's own USB, a device: the console (ACM0), the
 *     typing (ACM1); the settings, the keyboard's translation, the UART;
 *   - core 1: the USB-A port, a host, in PIO (Pico-PIO-USB, at 120 MHz):
 *     enumerates, reads each device's descriptors, takes HID reports.
 * Core 1 hands over through a table of devices (under a spin lock) and a
 * queue of reports. Core 1 runs from flash too: keeping the settings
 * (S) pauses it while the flash is written.
 */

#include <string.h>
#include "pico/stdlib.h"
#include "pico/binary_info.h"
#include "pico/multicore.h"
#include "pico/util/queue.h"
#include "hardware/clocks.h"
#include "hardware/sync.h"
#include "hardware/uart.h"
#include "pio_usb.h"
#include "tusb.h"
#include "usbhost.h"
#include "tbn.h"

/* what Toolbelt's menu (and picotool info) says about it; bottom up (GCC) */
bi_decl(bi_program_description("USB host on the USB-A port: what is plugged in; a USB keyboard as serial"));
bi_decl(bi_program_url("https://github.com/machdyne/toolbench (docs/usbhost.md)"));
bi_decl(bi_program_feature("UART TX (if set): the typing too"));
bi_decl(bi_program_feature("Second serial port (ACM1): a USB keyboard's typing, or HID reports"));
bi_decl(bi_program_feature("First serial port (ACM0): the devices, their descriptors (I)"));

#define DATA_ITF 1

static struct uh_cfg cfg;
static struct uh_app app;
static struct tbn_form form;

/* ---- between the cores ---- */

static struct uh_dev shared[UH_DEVS];   /* core 1 writes, core 0 copies */
static volatile uint32_t shared_gen;
static spin_lock_t *lock;

struct report {
	uint8_t addr, inst, proto, len;
	uint8_t data[64];
};
static queue_t reports;

/* ---- core 1: the host ---- */

static volatile uint32_t pending;       /* devices to read the descriptors of (bit: address) */
static struct uh_dev reading;

static void publish(const struct uh_dev *d, int gone_addr) {
	uint32_t s = spin_lock_blocking(lock);
	if (gone_addr) {
		for (int i = 0; i < UH_DEVS; i++)
			if (shared[i].used && shared[i].addr == gone_addr) shared[i].used = 0;
	} else {
		int at = -1;
		for (int i = 0; i < UH_DEVS; i++) if (shared[i].used && shared[i].addr == d->addr) at = i;
		for (int i = 0; i < UH_DEVS && at < 0; i++) if (!shared[i].used) at = i;
		if (at >= 0) shared[at] = *d;
	}
	shared_gen++;
	spin_unlock(lock, s);
}

static void read_string(uint8_t addr, uint8_t index, char *s, int n) {
	static uint16_t buf[64];
	s[0] = 0;
	if (!index) return;
	memset(buf, 0, sizeof buf);
	if (tuh_descriptor_get_string_sync(addr, index, 0x0409, buf, sizeof buf) == XFER_RESULT_SUCCESS)
		uh_utf16((const uint8_t *)buf, sizeof buf, s, n);
}

static void read_device(uint8_t addr) {
	struct uh_dev *d = &reading;
	memset(d, 0, sizeof *d);
	d->used = 1;
	d->addr = addr;
	d->speed = (uint8_t)tuh_speed_get(addr);
	publish(d, 0);                          /* "reading" while it is */
	if (tuh_descriptor_get_device_sync(addr, d->dev, 18) != XFER_RESULT_SUCCESS) {
		d->ready = 2;
		publish(d, 0);
		return;
	}
	static uint8_t head[9];
	if (tuh_descriptor_get_configuration_sync(addr, 0, head, 9) == XFER_RESULT_SUCCESS) {
		uint16_t total = (uint16_t)(head[2] | head[3] << 8);
		if (total > UH_CFG_MAX) total = UH_CFG_MAX;
		if (total >= 9 && tuh_descriptor_get_configuration_sync(addr, 0, d->cfg, total) == XFER_RESULT_SUCCESS)
			d->cfg_len = total;
	}
	read_string(addr, d->dev[14], d->mfr, sizeof d->mfr);
	read_string(addr, d->dev[15], d->prod, sizeof d->prod);
	read_string(addr, d->dev[16], d->serial, sizeof d->serial);
	d->ready = 1;
	publish(d, 0);
}

void tuh_mount_cb(uint8_t addr) { pending |= 1u << (addr & 31); }

void tuh_umount_cb(uint8_t addr) {
	pending &= ~(1u << (addr & 31));
	publish(NULL, addr);
}

void tuh_hid_mount_cb(uint8_t addr, uint8_t inst, uint8_t const *desc, uint16_t len) {
	(void)desc;
	(void)len;
	tuh_hid_receive_report(addr, inst);
}

void tuh_hid_umount_cb(uint8_t addr, uint8_t inst) { (void)addr; (void)inst; }

void tuh_hid_report_received_cb(uint8_t addr, uint8_t inst, uint8_t const *r, uint16_t len) {
	struct report e = { addr, inst, tuh_hid_interface_protocol(addr, inst), (uint8_t)(len > 64 ? 64 : len), { 0 } };
	memcpy(e.data, r, e.len);
	queue_try_add(&reports, &e);
	tuh_hid_receive_report(addr, inst);
}

static void core1_main(void) {
	multicore_lockout_victim_init();        /* core 0 pauses it to write the flash */
	pio_usb_configuration_t pc = PIO_USB_DEFAULT_CONFIG;
	pc.pin_dp = (uint8_t)uh_pin_dp;
	pc.pinout = PIO_USB_PINOUT_DMDP;        /* D- the pin below D+ */
	tuh_configure(1, TUH_CFGID_RPI_PIO_USB_CONFIGURATION, &pc);
	tuh_init(1);
	for (;;) {
		tuh_task();
		uint32_t p = pending;
		if (p) {
			int addr = __builtin_ctz(p);
			pending &= ~(1u << addr);
			read_device((uint8_t)addr);
		}
	}
}

/* ---- core 0 ---- */

static struct { uint8_t addr, inst; struct uh_kbd k; } kbds[4];

static struct uh_kbd *kbd_of(uint8_t addr, uint8_t inst) {
	for (int i = 0; i < 4; i++) if (kbds[i].addr == addr && kbds[i].inst == inst) return &kbds[i].k;
	for (int i = 0; i < 4; i++)
		if (!kbds[i].addr) {
			kbds[i].addr = addr;
			kbds[i].inst = inst;
			memset(&kbds[i].k, 0, sizeof kbds[i].k);
			return &kbds[i].k;
		}
	return NULL;
}

static int uart_on = -1;

static void uart_setup(void) {
	if (uart_on >= 0) {
		uart_deinit(UART_INSTANCE(uart_on));
		uart_on = -1;
	}
	static int pin = -1;
	if (pin >= 0) { gpio_init((uint)pin); pin = -1; }
	char why[100];
	if (cfg.uart_tx < 0 || uh_check(&cfg, why, sizeof why)) return;
	uart_on = uh_uart_of_tx(cfg.uart_tx);
	uart_init(UART_INSTANCE(uart_on), (uint)cfg.baud);
	gpio_set_function((uint)cfg.uart_tx, GPIO_FUNC_UART);
	pin = cfg.uart_tx;
}

static void port_write(const char *s, int n) {
	if (!n || !tud_cdc_n_connected(DATA_ITF)) return;
	if ((int)tud_cdc_n_write_available(DATA_ITF) < n) return;      /* no one reading: dropped */
	tud_cdc_n_write(DATA_ITF, s, (uint32_t)n);
	tud_cdc_n_write_flush(DATA_ITF);
}

static void typing(const char *t, int n) {
	if (!n) return;
	if (cfg.port == UH_PORT_TEXT) port_write(t, n);
	if (uart_on >= 0) uart_write_blocking(UART_INSTANCE(uart_on), (const uint8_t *)t, (size_t)n);
	uh_typed(&app, t, n);
}

static int take_reports(void) {
	struct report e;
	int any = 0;
	while (queue_try_remove(&reports, &e)) {
		any = 1;
		app.reports++;
		if (cfg.port == UH_PORT_REPORTS) {
			char line[240];
			port_write(line, uh_report_line(e.addr, e.inst, e.proto, e.data, e.len, line, sizeof line));
		}
		if (e.proto == HID_ITF_PROTOCOL_KEYBOARD) {
			struct uh_kbd *k = kbd_of(e.addr, e.inst);
			char t[64];
			if (k) typing(t, uh_kbd_report(k, &cfg, e.data, e.len, t, sizeof t));
		} else if (e.proto == HID_ITF_PROTOCOL_MOUSE) {
			uh_mouse_text(e.data, e.len, app.mouse, sizeof app.mouse);
		}
	}
	return any;
}

static void take_devices(void) {
	static uint32_t seen;
	if (shared_gen == seen) return;
	uint32_t s = spin_lock_blocking(lock);
	seen = shared_gen;
	memcpy(app.devs, shared, sizeof app.devs);
	spin_unlock(lock, s);
	/* keyboards no longer there */
	for (int i = 0; i < 4; i++) {
		int there = 0;
		for (int j = 0; j < UH_DEVS; j++) there |= app.devs[j].used && app.devs[j].addr == kbds[i].addr;
		if (!there) kbds[i].addr = 0;
	}
	tbn_form_status(&form);
	if (tbn_form_page_shown(&form, app.page)) { uh_page(&app); tbn_form_page_changed(&form); }
}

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

static void act(enum tbn_act a) {
	switch (a) {
	case TBN_ACT_NONE: break;
	case TBN_ACT_APPLY: uart_setup(); tbn_form_changed(&form); break;
	case TBN_ACT_SAVE: {
		multicore_lockout_start_blocking();
		bool ok = tbn_store_save(UH_MAGIC, &cfg, sizeof cfg);
		multicore_lockout_end_blocking();
		tbn_form_message(&form, ok ? "Kept: these settings come back at the next start."
		                           : "Error: the settings could not be written to the flash.", !ok);
		break;
	}
	case TBN_ACT_LOAD:
		if (!tbn_store_load(UH_MAGIC, &cfg, sizeof cfg) || !uh_cfg_valid(&cfg)) uh_cfg_defaults(&cfg);
		uart_setup();
		tbn_form_changed(&form);
		tbn_form_message(&form, "Back to the kept settings.", 0);
		break;
	case TBN_ACT_DEFAULTS: {
		uint8_t ui = cfg.ui, theme = cfg.theme;
		uh_cfg_defaults(&cfg);
		cfg.ui = ui;
		cfg.theme = theme;
		uart_setup();
		tbn_form_changed(&form);
		tbn_form_message(&form, "The board's defaults (S keeps them).", 0);
		break;
	}
	case TBN_ACT_TOOLBELT:
	case TBN_ACT_BOOTLOADER:
		multicore_reset_core1();        /* the port: let go */
		tbn_form_leave(&form);
		console_out(NULL, a == TBN_ACT_TOOLBELT ? "Toolbench usbhost: back to Toolbelt\r\n" : "Toolbench usbhost: the bootloader\r\n");
		for (int k = 0; k < 20; k++) { tud_task(); sleep_ms(5); }
		if (a == TBN_ACT_TOOLBELT) tbn_back_to_toolbelt();
		tbn_bootloader();
		break;
	}
}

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
	/* PIO USB's bit timing: clk_sys a multiple of 12 MHz */
	set_sys_clock_khz(120000, true);
	led_init(TBN_LED_RUN, TBN_LED_RUN_ACTIVE_LOW);
	led_init(TBN_LED_ACT, TBN_LED_ACT_ACTIVE_LOW);
	led(TBN_LED_RUN, TBN_LED_RUN_ACTIVE_LOW, 1);
	if (uh_pin_pullup >= 0) { gpio_init((uint)uh_pin_pullup); gpio_disable_pulls((uint)uh_pin_pullup); }
	if (uh_pin_vbus >= 0) { gpio_init((uint)uh_pin_vbus); gpio_disable_pulls((uint)uh_pin_vbus); }

	if (!tbn_store_load(UH_MAGIC, &cfg, sizeof cfg) || !uh_cfg_valid(&cfg)) uh_cfg_defaults(&cfg);
	uh_console_bind(&cfg, TBN_VERSION);
	app.cfg = &cfg;
	app.vbus = uh_pin_vbus >= 0 ? gpio_get((uint)uh_pin_vbus) : -1;
	lock = spin_lock_instance((uint)spin_lock_claim_unused(true));
	queue_init(&reports, sizeof(struct report), 32);
	uart_setup();
	tbn_form_init(&form, &uh_tool, &app, &cfg.ui, &cfg.theme, tbn_toolbelt_present(), console_out, NULL);
	tud_init(0);
	multicore_reset_core1();
	multicore_launch_core1(core1_main);

	int connected = 0;
	uint32_t last = to_ms_since_boot(get_absolute_time()), blink = 0, vbus_ms = 0;
	for (;;) {
		tud_task();
		uint32_t now = to_ms_since_boot(get_absolute_time()), dt = now - last;
		last = now;
		int c = tud_cdc_n_connected(0);
		if (c && !connected) tbn_form_terminal(&form);
		connected = c;
		while (tud_cdc_n_available(0)) {
			char b[32];
			uint32_t n = tud_cdc_n_read(0, b, sizeof b);
			for (uint32_t k = 0; k < n; k++) act(tbn_form_key(&form, b[k]));
		}
		while (tud_cdc_n_available(DATA_ITF)) { char b[32]; tud_cdc_n_read(DATA_ITF, b, sizeof b); }
		act(tbn_form_tick(&form, dt));
		take_devices();
		int news = take_reports();
		for (int i = 0; i < 4; i++) {
			if (!kbds[i].addr) continue;
			char t[64];
			int n = uh_kbd_tick(&kbds[i].k, &cfg, dt, t, sizeof t);
			if (n) { typing(t, n); news = 1; }
		}
		if (news) { blink = now; tbn_form_status(&form); }
		if (uh_pin_vbus >= 0 && now - vbus_ms > 200) {
			vbus_ms = now;
			int v = gpio_get((uint)uh_pin_vbus);
			if (v != app.vbus) { app.vbus = v; tbn_form_status(&form); }
		}
		led(TBN_LED_ACT, TBN_LED_ACT_ACTIVE_LOW, now - blink < 50);
	}
}
