/*
 * Toolbench usbhost: its USB device. Two serial ports (CDC ACM): the
 * console (ACM0) and a USB keyboard's typing (ACM1). Machdyne's
 * 2E8A:1025, as Toolbelt and the other tools (docs/usbhost.md); the serial
 * number is the flash chip's unique ID.
 */

#include "tusb.h"
#include "pico/unique_id.h"

#ifndef TBN_USB_BCD
#define TBN_USB_BCD 0x2000
#endif

#define USB_VID 0x2E8A
#define USB_PID 0x1025
#define NCDC 2

static const tusb_desc_device_t device = {
	.bLength = sizeof(tusb_desc_device_t),
	.bDescriptorType = TUSB_DESC_DEVICE,
	.bcdUSB = 0x0200,
	/* interface associations: a composite device */
	.bDeviceClass = TUSB_CLASS_MISC,
	.bDeviceSubClass = MISC_SUBCLASS_COMMON,
	.bDeviceProtocol = MISC_PROTOCOL_IAD,
	.bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
	.idVendor = USB_VID,
	.idProduct = USB_PID,
	.bcdDevice = TBN_USB_BCD,
	.iManufacturer = 1,
	.iProduct = 2,
	.iSerialNumber = 3,
	.bNumConfigurations = 1,
};

const uint8_t *tud_descriptor_device_cb(void) { return (const uint8_t *)&device; }

#define CONFIG_LEN (TUD_CONFIG_DESC_LEN + NCDC * TUD_CDC_DESC_LEN)

/* port i: interfaces 2i (control) and 2i+1 (data); endpoints: notification
 * 0x81+i, data out 0x06+i, data in 0x86+i; its name: string 4+i */
#define CDC(i) TUD_CDC_DESCRIPTOR(2 * (i), 4 + (i), 0x81 + (i), 8, 0x06 + (i), 0x86 + (i), 64)

static const uint8_t configuration[] = {
	TUD_CONFIG_DESCRIPTOR(1, 2 * NCDC, 0, CONFIG_LEN, 0x00, 100),
	CDC(0), CDC(1),
};

const uint8_t *tud_descriptor_configuration_cb(uint8_t index) {
	(void)index;
	return configuration;
}

static const char *const strings[] = {
	[1] = "Machdyne",
	[2] = "Toolbench usbhost",
	[4] = "Toolbench usbhost console",
	[5] = "Toolbench usbhost keyboard",
};

static uint16_t desc_str[40];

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
		pico_get_unique_board_id_string(serial, sizeof serial);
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
