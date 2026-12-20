/*
 * Toolbench: the Machdyne Werkzeug. The IO header (IO 1-18) and the PMOD
 * (top row 1-4, bottom row 7-10); GPIO20 and 21 are the LEDs, 22 to 25 the
 * USB host port.
 */

#include "tbn_board.h"

static const char *const labels[30] = {
	[0] = "IO 1", [1] = "IO 2", [2] = "IO 3", [3] = "IO 4", [4] = "IO 5", [5] = "IO 6",
	[6] = "IO 7", [7] = "IO 8", [8] = "IO 11", [9] = "IO 12", [10] = "IO 13", [11] = "IO 14",
	[26] = "IO 15", [27] = "IO 16", [28] = "IO 17", [29] = "IO 18",
	[19] = "PMOD 1", [17] = "PMOD 2", [15] = "PMOD 3", [13] = "PMOD 4",
	[18] = "PMOD 7", [16] = "PMOD 8", [14] = "PMOD 9", [12] = "PMOD 10",
};

const struct tbn_board tbn_board = {
	.name = "Werkzeug",
	.reserved = 1u << 20 | 1u << 21 | 1u << 22 | 1u << 23 | 1u << 24 | 1u << 25,
	.labels = labels,
};
