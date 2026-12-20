/* Toolbench scope: a board's defaults are valid and can run (make -C test) */
#include <stdio.h>
#include "scope.h"

int main(void) {
	struct scope_cfg c;
	char why[100];
	scope_cfg_defaults(&c);
	const char *w = scope_check(&c, why, sizeof why);
	if (!scope_cfg_valid(&c) || w) {
		printf("%s: scope's defaults: %s\n", tbn_board.name, w ? w : "not valid");
		return 1;
	}
	printf("%s: scope's defaults ok (ADC%d)\n", tbn_board.name,
	       (int)c.input);
	return 0;
}
