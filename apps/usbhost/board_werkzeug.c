/*
 * Toolbench usbhost on the Machdyne Werkzeug: its USB-A port (D- GPIO23,
 * D+ GPIO24; GPIO22 high when the switch by the port gives it VBUS; GPIO25
 * the D+ pull-up, for a device: left floating). Typing to the second
 * serial port; no UART until one is set (IO 1 is GPIO0, UART0's TX).
 */

#include "usbhost.h"

#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
#include "pico/binary_info.h"
bi_decl(bi_program_feature("Power: the switch by the USB-A port (VBUS)"));
#endif

const int uh_pin_dp = 24, uh_pin_vbus = 22, uh_pin_pullup = 25;

const struct uh_cfg uh_defaults = {
	.port = UH_PORT_TEXT, .layout = UH_LAYOUT_US, .enter = UH_ENTER_CR, .uart_tx = -1, .baud = 115200,
	.repeat = 1, .ui = 3, .theme = 0,
};
