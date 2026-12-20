/* Toolbench usbhost: TinyUSB, both stacks. Device (port 0, the RP2040's
 * USB): two serial ports, the console and the typing. Host (port 1, the
 * USB-A port in PIO, Pico-PIO-USB): HID, a hub, any device's descriptors. */
#ifndef TUSB_CONFIG_H
#define TUSB_CONFIG_H

#define CFG_TUSB_RHPORT0_MODE   OPT_MODE_DEVICE
#define CFG_TUSB_RHPORT1_MODE   OPT_MODE_HOST
#define CFG_TUSB_OS             OPT_OS_PICO

#define CFG_TUD_ENABLED         1
#define CFG_TUD_ENDPOINT0_SIZE  64
#define CFG_TUD_CDC             2
#define CFG_TUD_MSC             0
#define CFG_TUD_HID             0
#define CFG_TUD_MIDI            0
#define CFG_TUD_VENDOR          0
#define CFG_TUD_CDC_RX_BUFSIZE  512
#define CFG_TUD_CDC_TX_BUFSIZE  4096
#define CFG_TUD_CDC_EP_BUFSIZE  64

#define CFG_TUH_ENABLED         1
#define CFG_TUH_RPI_PIO_USB     1
#define CFG_TUH_ENUMERATION_BUFSIZE 256
#define CFG_TUH_HUB             1
#define CFG_TUH_DEVICE_MAX      (3 * CFG_TUH_HUB + 1)
#define CFG_TUH_HID             (3 * CFG_TUH_DEVICE_MAX)
#define CFG_TUH_HID_EPIN_BUFSIZE  64
#define CFG_TUH_HID_EPOUT_BUFSIZE 64

#endif
