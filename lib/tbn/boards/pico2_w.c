/*
 * Toolbench: the Raspberry Pi Pico 2 W (RP2350A): the Pico's pinout. GPIO23, 24, 25 and 29 drive the wireless chip (29 also reads VSYS / 3).
 */

#include "tbn_board.h"

static const char *const labels[30] = {
	[0] = "pin 1", [1] = "pin 2", [2] = "pin 4", [3] = "pin 5", [4] = "pin 6", [5] = "pin 7",
	[6] = "pin 9", [7] = "pin 10", [8] = "pin 11", [9] = "pin 12", [10] = "pin 14", [11] = "pin 15",
	[12] = "pin 16", [13] = "pin 17", [14] = "pin 19", [15] = "pin 20", [16] = "pin 21",
	[17] = "pin 22", [18] = "pin 24", [19] = "pin 25", [20] = "pin 26", [21] = "pin 27",
	[22] = "pin 29", [26] = "pin 31", [27] = "pin 32", [28] = "pin 34",
};

const struct tbn_board tbn_board = {
	.name = "Raspberry Pi Pico 2 W",
	.reserved = 1u << 23 | 1u << 24 | 1u << 25 | 1u << 29,
	.labels = labels,
};
