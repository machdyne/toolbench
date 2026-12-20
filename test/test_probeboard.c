/* Toolbench probe: a board's defaults are valid and can run (make -C test) */
#include <stdio.h>
#include "probe.h"

int main(void) {
	struct probe_cfg c;
	char why[100];
	probe_cfg_defaults(&c);
	const char *w = probe_check(&c, why, sizeof why);
	if (!probe_cfg_valid(&c) || w) {
		printf("%s: probe's defaults: %s\n", tbn_board.name, w ? w : "not valid");
		return 1;
	}
	printf("%s: probe's defaults ok (SWCLK GPIO%d, SWDIO %d, nRESET %d)\n", tbn_board.name, (int)c.swclk, (int)c.swdio, (int)c.nreset);
	return 0;
}
