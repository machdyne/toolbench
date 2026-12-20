/* Toolbench gen: a board's defaults are valid and can run (make -C test) */
#include <stdio.h>
#include "gen.h"

int main(void) {
	struct gen_cfg c;
	char why[100];
	gen_cfg_defaults(&c);
	const char *w = gen_check(&c, why, sizeof why);
	if (!gen_cfg_valid(&c) || w) {
		printf("%s: gen's defaults: %s\n", tbn_board.name, w ? w : "not valid");
		return 1;
	}
	printf("%s: gen's defaults ok (A GPIO%d, B GPIO%d, counter GPIO%d)\n", tbn_board.name,
	       (int)c.pin[0], (int)c.pin[1], (int)c.cnt);
	return 0;
}
