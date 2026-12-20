/*
 * Toolbench probe: its USB device (docs/probe.md).
 *
 *   interfaces 0, 1: a serial port (CDC ACM), the console
 *   interface 2:     CMSIS-DAP v2: two bulk endpoints, 0x03 out and 0x83
 *                    in, the interface named "CMSIS-DAP v2" (how OpenOCD,
 *                    probe-rs and pyOCD find it)
 *
 * CMSIS-DAP v2 works in packets: a command is one OUT packet, its
 * response one IN packet. TinyUSB's vendor class runs packets together
 * into a stream (and adds zero-length packets after full ones), so the
 * DAP interface has a small driver of its own here (usbd_app_driver_get_cb).
 *
 * For Windows: a Microsoft OS 2.0 descriptor set (in the BOS) asks for
 * WinUSB on interface 2, with CMSIS-DAP's interface GUID: no driver to
 * install. Machdyne's 2E8A:1025 as the other tools; the serial number is
 * the flash chip's unique ID.
 */

#include <string.h>
#include "tusb.h"
#include "device/usbd_pvt.h"
#include "pico/unique_id.h"
#include "probe_usb.h"

#ifndef TBN_USB_BCD
#define TBN_USB_BCD 0x2000
#endif

#define ITF_CDC 0
#define ITF_DAP 2
#define EP_NOTIF 0x81
#define EP_CDC_OUT 0x02
#define EP_CDC_IN 0x82
#define EP_DAP_OUT 0x03
#define EP_DAP_IN 0x83
#define VENDOR_MS 0x01          /* the vendor request for the MS OS 2.0 descriptors */

static const tusb_desc_device_t device = {
	.bLength = sizeof(tusb_desc_device_t),
	.bDescriptorType = TUSB_DESC_DEVICE,
	.bcdUSB = 0x0210,               /* 2.1: there is a BOS */
	.bDeviceClass = TUSB_CLASS_MISC,
	.bDeviceSubClass = MISC_SUBCLASS_COMMON,
	.bDeviceProtocol = MISC_PROTOCOL_IAD,
	.bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
	.idVendor = 0x2E8A,
	.idProduct = 0x1025,
	.bcdDevice = TBN_USB_BCD,
	.iManufacturer = 1,
	.iProduct = 2,
	.iSerialNumber = 3,
	.bNumConfigurations = 1,
};

const uint8_t *tud_descriptor_device_cb(void) { return (const uint8_t *)&device; }

#define CONFIG_LEN (TUD_CONFIG_DESC_LEN + TUD_CDC_DESC_LEN + TUD_VENDOR_DESC_LEN)

static const uint8_t configuration[] = {
	TUD_CONFIG_DESCRIPTOR(1, 3, 0, CONFIG_LEN, 0x00, 100),
	TUD_CDC_DESCRIPTOR(ITF_CDC, 4, EP_NOTIF, 8, EP_CDC_OUT, EP_CDC_IN, 64),
	TUD_VENDOR_DESCRIPTOR(ITF_DAP, 5, EP_DAP_OUT, EP_DAP_IN, DAP_PACKET),
};

const uint8_t *tud_descriptor_configuration_cb(uint8_t index) { (void)index; return configuration; }

/* ---- Microsoft OS 2.0: WinUSB on the DAP interface ---- */

#define MS_OS_20_LEN 0xB2

static const uint8_t bos[] = {
	TUD_BOS_DESCRIPTOR(TUD_BOS_DESC_LEN + TUD_BOS_MICROSOFT_OS_DESC_LEN, 1),
	TUD_BOS_MS_OS_20_DESCRIPTOR(MS_OS_20_LEN, VENDOR_MS),
};

const uint8_t *tud_descriptor_bos_cb(void) { return bos; }

static const uint8_t ms_os_20[MS_OS_20_LEN] = {
	U16_TO_U8S_LE(0x000A), U16_TO_U8S_LE(MS_OS_20_SET_HEADER_DESCRIPTOR), U32_TO_U8S_LE(0x06030000),
	U16_TO_U8S_LE(MS_OS_20_LEN),
	U16_TO_U8S_LE(0x0008), U16_TO_U8S_LE(MS_OS_20_SUBSET_HEADER_CONFIGURATION), 0, 0,
	U16_TO_U8S_LE(MS_OS_20_LEN - 0x0A),
	U16_TO_U8S_LE(0x0008), U16_TO_U8S_LE(MS_OS_20_SUBSET_HEADER_FUNCTION), ITF_DAP, 0,
	U16_TO_U8S_LE(MS_OS_20_LEN - 0x0A - 0x08),
	U16_TO_U8S_LE(0x0014), U16_TO_U8S_LE(MS_OS_20_FEATURE_COMPATBLE_ID),
	'W', 'I', 'N', 'U', 'S', 'B', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	U16_TO_U8S_LE(MS_OS_20_LEN - 0x0A - 0x08 - 0x08 - 0x14), U16_TO_U8S_LE(MS_OS_20_FEATURE_REG_PROPERTY),
	U16_TO_U8S_LE(0x0007), U16_TO_U8S_LE(0x002A),
	'D', 0, 'e', 0, 'v', 0, 'i', 0, 'c', 0, 'e', 0, 'I', 0, 'n', 0, 't', 0, 'e', 0,
	'r', 0, 'f', 0, 'a', 0, 'c', 0, 'e', 0, 'G', 0, 'U', 0, 'I', 0, 'D', 0, 's', 0, 0, 0,
	U16_TO_U8S_LE(0x0050),
	/* CMSIS-DAP v2's interface GUID */
	'{', 0, 'C', 0, 'D', 0, 'B', 0, '3', 0, 'B', 0, '5', 0, 'A', 0, 'D', 0, '-', 0,
	'2', 0, '9', 0, '3', 0, 'B', 0, '-', 0, '4', 0, '6', 0, '6', 0, '3', 0, '-', 0,
	'A', 0, 'A', 0, '3', 0, '6', 0, '-', 0, '1', 0, 'A', 0, 'A', 0, 'E', 0, '4', 0,
	'6', 0, '4', 0, '6', 0, '3', 0, '7', 0, '7', 0, '6', 0, '}', 0, 0, 0, 0, 0,
};

bool tud_vendor_control_xfer_cb(uint8_t rhport, uint8_t stage, tusb_control_request_t const *request) {
	if (stage != CONTROL_STAGE_SETUP) return true;
	if (request->bmRequestType_bit.type == TUSB_REQ_TYPE_VENDOR && request->bRequest == VENDOR_MS && request->wIndex == 7)
		return tud_control_xfer(rhport, request, (void *)(uintptr_t)ms_os_20, sizeof ms_os_20);
	return false;
}

/* ---- strings ---- */

static const char *const strings[] = {
	[1] = "Machdyne",
	[2] = "Toolbench probe CMSIS-DAP",
	[4] = "Toolbench probe console",
	[5] = "CMSIS-DAP v2",
};

static uint16_t desc_str[40];

void probe_serial(char *s, int n) { pico_get_unique_board_id_string(s, (uint)n); }

const uint16_t *tud_descriptor_string_cb(uint8_t index, uint16_t langid) {
	(void)langid;
	char serial[2 * PICO_UNIQUE_BOARD_ID_SIZE_BYTES + 1];
	const char *s;
	if (index == 0) {
		desc_str[1] = 0x0409;
		desc_str[0] = (uint16_t)(TUSB_DESC_STRING << 8 | 4);
		return desc_str;
	}
	if (index == 3) {
		probe_serial(serial, sizeof serial);
		s = serial;
	} else if (index < sizeof strings / sizeof strings[0] && strings[index]) {
		s = strings[index];
	} else {
		return NULL;
	}
	size_t n = strlen(s);
	if (n > 39) n = 39;
	for (size_t i = 0; i < n; i++) desc_str[1 + i] = (uint8_t)s[i];
	desc_str[0] = (uint16_t)(TUSB_DESC_STRING << 8 | (2 * n + 2));
	return desc_str;
}

/* ---- the DAP interface: packets in, packets out ---- */

static uint8_t rhport_, ep_out, ep_in;
static uint8_t rxq[DAP_PACKETS][DAP_PACKET], txq[DAP_PACKETS][DAP_PACKET];
static uint16_t rxn[DAP_PACKETS], txn[DAP_PACKETS];
static volatile int rx_h, rx_c, tx_h, tx_c, rx_armed, tx_busy, opened;
static uint8_t rx_buf[DAP_PACKET], tx_buf[DAP_PACKET];

static void arm_rx(void) {
	if (!opened || rx_armed || rx_c >= DAP_PACKETS) return;
	if (usbd_edpt_xfer(rhport_, ep_out, rx_buf, DAP_PACKET)) rx_armed = 1;
}

static void send_next(void) {
	if (!opened || tx_busy || !tx_c) return;
	memcpy(tx_buf, txq[tx_h], txn[tx_h]);
	if (usbd_edpt_xfer(rhport_, ep_in, tx_buf, txn[tx_h])) {
		tx_busy = 1;
		tx_h = (tx_h + 1) % DAP_PACKETS;
		tx_c--;
	}
}

static void dap_drv_init(void) { rx_h = rx_c = tx_h = tx_c = rx_armed = tx_busy = opened = 0; }
static void dap_drv_reset(uint8_t rhport) { (void)rhport; dap_drv_init(); }

static uint16_t dap_drv_open(uint8_t rhport, tusb_desc_interface_t const *itf, uint16_t max_len) {
	if (itf->bInterfaceClass != TUSB_CLASS_VENDOR_SPECIFIC || itf->bInterfaceNumber != ITF_DAP) return 0;
	uint16_t len = (uint16_t)(sizeof(tusb_desc_interface_t) + itf->bNumEndpoints * sizeof(tusb_desc_endpoint_t));
	if (max_len < len) return 0;
	const uint8_t *p = tu_desc_next(itf);
	for (int i = 0; i < itf->bNumEndpoints; i++) {
		const tusb_desc_endpoint_t *ep = (const tusb_desc_endpoint_t *)p;
		if (!usbd_edpt_open(rhport, ep)) return 0;
		if (tu_edpt_dir(ep->bEndpointAddress) == TUSB_DIR_IN) ep_in = ep->bEndpointAddress;
		else ep_out = ep->bEndpointAddress;
		p = tu_desc_next(p);
	}
	rhport_ = rhport;
	dap_drv_init();
	opened = 1;
	arm_rx();
	return len;
}

static bool dap_drv_control(uint8_t rhport, uint8_t stage, tusb_control_request_t const *request) {
	(void)rhport; (void)stage; (void)request;
	return false;
}

static bool dap_drv_xfer(uint8_t rhport, uint8_t ep, xfer_result_t result, uint32_t n) {
	(void)rhport; (void)result;
	if (ep == ep_out) {
		rx_armed = 0;
		if (n && rx_c < DAP_PACKETS) {
			int at = (rx_h + rx_c) % DAP_PACKETS;
			memcpy(rxq[at], rx_buf, n);
			rxn[at] = (uint16_t)n;
			rx_c++;
		}
		arm_rx();
		return true;
	}
	if (ep == ep_in) {
		tx_busy = 0;
		send_next();
		return true;
	}
	return false;
}

static const usbd_class_driver_t dap_driver = {
#if CFG_TUSB_DEBUG >= 2
	.name = "DAP",
#endif
	.init = dap_drv_init,
	.reset = dap_drv_reset,
	.open = dap_drv_open,
	.control_xfer_cb = dap_drv_control,
	.xfer_cb = dap_drv_xfer,
	.sof = NULL,
};

usbd_class_driver_t const *usbd_app_driver_get_cb(uint8_t *count) {
	*count = 1;
	return &dap_driver;
}

int probe_usb_command(uint8_t *buf) {
	if (!rx_c) return -1;
	int n = rxn[rx_h];
	memcpy(buf, rxq[rx_h], (size_t)n);
	rx_h = (rx_h + 1) % DAP_PACKETS;
	rx_c--;
	arm_rx();
	return n;
}

int probe_usb_can_respond(void) { return tx_c < DAP_PACKETS; }

void probe_usb_respond(const uint8_t *buf, int n) {
	if (tx_c >= DAP_PACKETS || n <= 0) return;
	int at = (tx_h + tx_c) % DAP_PACKETS;
	memcpy(txq[at], buf, (size_t)n);
	txn[at] = (uint16_t)n;
	tx_c++;
	send_next();
}
