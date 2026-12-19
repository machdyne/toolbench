/*
 * Toolbench bridge: a board's defaults (apps/bridge/board_NAME.c) are
 * sound: each port's pins free and its own, every port can run with all
 * four on, port 1 on. Built once per board (Makefile).
 */
#include <stdio.h>
#include "bridge.h"

int main(void) {
	struct br_cfg c;
	struct br_plan p[BR_PORTS];
	int bad = 0;
	br_defaults(&c, &br_board);
	if (!c.port[0].on) { printf("FAIL %s: port 1 is off\n", br_board.name); bad++; }
	for (int i = 0; i < BR_PORTS; i++) c.port[i].on = 1;
	br_plan(&c, &br_board, p);
	for (int i = 0; i < BR_PORTS; i++) {
		const char *why = br_check(&c, &br_board, i);
		if (why || p[i].engine == BR_ENG_OFF) {
			printf("FAIL %s: port %d: %s\n", br_board.name, i + 1, why ? why : p[i].why);
			bad++;
		}
	}
	printf("%s: defaults %s\n", br_board.name, bad ? "FAILED" : "ok");
	return bad != 0;
}
