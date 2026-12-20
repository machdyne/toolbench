/*
 * Toolbench bridge on the Raspberry Pi Pico: the defaults and pin names.
 * Port 1 is UART0 on GP0 (TX, pin 1) and GP1 (RX, pin 2), the Pico's
 * usual UART.
 */

#ifndef BR_BOARD_NAME
#define BR_BOARD_NAME "Raspberry Pi Pico"      /* boards with its pinout say their own */
#endif

#include "bridge.h"

#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
#include "pico/binary_info.h"
bi_decl(bi_program_feature("Port 1: GPIO0 TX, GPIO1 RX (pins 1 and 2)"));
#endif

static const char *const labels[30] = {
	[0] = "pin 1", [1] = "pin 2", [2] = "pin 4", [3] = "pin 5", [4] = "pin 6", [5] = "pin 7",
	[6] = "pin 9", [7] = "pin 10", [8] = "pin 11", [9] = "pin 12", [10] = "pin 14", [11] = "pin 15",
	[12] = "pin 16", [13] = "pin 17", [14] = "pin 19", [15] = "pin 20", [16] = "pin 21",
	[17] = "pin 22", [18] = "pin 24", [19] = "pin 25", [20] = "pin 26", [21] = "pin 27",
	[22] = "pin 29", [26] = "pin 31", [27] = "pin 32", [28] = "pin 34",
};

#define PORT(on_, tx_, rx_) \
	{ .on = on_, .tx = tx_, .rx = rx_, .rts = BR_NONE, .cts = BR_NONE, .dtr = BR_NONE, \
	  .bits = 8, .parity = BR_PAR_NONE, .stop = 1, .flow = BR_FLOW_NONE, .follow = 1, .baud = 115200 }

const struct br_board br_board = {
	.name = BR_BOARD_NAME,
	/* the power supply's mode (23), VBUS sense (24), the LED (25), VSYS (29) */
	.reserved = 1u << 23 | 1u << 24 | 1u << 25 | 1u << 29,
	.labels = labels,
	.defaults = {
		PORT(1, 0, 1),          /* UART0 */
		PORT(0, 4, 5),          /* UART1 */
		PORT(0, 8, 9),
		PORT(0, 12, 13),
	},
};
