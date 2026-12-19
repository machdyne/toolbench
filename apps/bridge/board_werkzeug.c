/*
 * Toolbench bridge on the Machdyne Werkzeug: the defaults and pin names.
 *
 * Port 1 is the PMOD connector's top row as Digilent's Pmod Type 3 UART,
 * from the Werkzeug's side: pin 1 CTS (GPIO19, in), pin 2 TXD (GPIO17,
 * out), pin 3 RXD (GPIO15, in), pin 4 RTS (GPIO13, out). A Pmod USBUART or
 * any Type 3 module plugs straight in. Those pins are not where the
 * RP2040's hardware UARTs are, so it runs in PIO.
 */

#include "bridge.h"

#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
#include "pico/binary_info.h"
bi_decl(bi_program_feature("Port 1: the Pmod top row, Pmod Type 3 (TX pin 2, RX pin 3)"));
#endif

static const char *const labels[30] = {
	[0] = "IO 1", [1] = "IO 2", [2] = "IO 3", [3] = "IO 4", [4] = "IO 5", [5] = "IO 6",
	[6] = "IO 7", [7] = "IO 8", [8] = "IO 11", [9] = "IO 12", [10] = "IO 13", [11] = "IO 14",
	[26] = "IO 15", [27] = "IO 16", [28] = "IO 17", [29] = "IO 18",
	[19] = "PMOD 1", [17] = "PMOD 2", [15] = "PMOD 3", [13] = "PMOD 4",
	[18] = "PMOD 7", [16] = "PMOD 8", [14] = "PMOD 9", [12] = "PMOD 10",
};

#define PORT(on_, tx_, rx_, rts_, cts_) \
	{ .on = on_, .tx = tx_, .rx = rx_, .rts = rts_, .cts = cts_, .dtr = BR_NONE, \
	  .bits = 8, .parity = BR_PAR_NONE, .stop = 1, .flow = BR_FLOW_NONE, .follow = 1, .baud = 115200 }

const struct br_board br_board = {
	.name = "Werkzeug",
	/* the LEDs (20, 21), the USB host port (22 to 25) */
	.reserved = 1u << 20 | 1u << 21 | 1u << 22 | 1u << 23 | 1u << 24 | 1u << 25,
	.labels = labels,
	.defaults = {
		PORT(1, 17, 15, 13, 19),        /* PMOD top row, Pmod Type 3 */
		PORT(0, 0, 1, BR_NONE, BR_NONE),        /* IO 1, 2: UART0 */
		PORT(0, 4, 5, BR_NONE, BR_NONE),        /* IO 5, 6: UART1 */
		PORT(0, 16, 14, 12, 18),        /* PMOD bottom row, Pmod Type 3 */
	},
};
