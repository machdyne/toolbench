/* Toolbench capture: a board's defaults are valid and can run (make -C test) */
#include <stdio.h>
#include "capture.h"

int main(void) {
	struct cap_cfg c;
	char why[100];
	cap_cfg_defaults(&c);
	const char *w = cap_check(&c, why, sizeof why);
	if (!cap_cfg_valid(&c) || w) {
		printf("%s: capture's defaults: %s\n", tbn_board.name, w ? w : "not valid");
		return 1;
	}
	printf("%s: capture's defaults ok (%d channels from GPIO%d)\n", tbn_board.name, cap_width(&c), (int)c.first);
	return 0;
}
