/*
 * Toolbench: what a tool needs to know about the board it runs on, shared
 * by the tools (lib/tbn/boards/NAME.c, chosen by TBN_BOARD). The bridge
 * still has its own copy in apps/bridge/board_NAME.c.
 */

#ifndef TBN_BOARD_H
#define TBN_BOARD_H

#include <stdint.h>

struct tbn_board {
	const char *name;               /* "Werkzeug" */
	uint32_t reserved;              /* GPIOs the board uses itself: no tool touches them */
	const char *const *labels;      /* 30 names, where a GPIO is on the board ("PMOD 2"), or NULL */
};

extern const struct tbn_board tbn_board;

#endif
