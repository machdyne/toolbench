/* Toolbench prog: a board's defaults are valid and can run (make -C test) */
#include <stdio.h>
#include "prog.h"

int main(void) {
	struct prog_cfg c;
	char why[100];
	prog_cfg_defaults(&c);
	const char *w = prog_check(&c, why, sizeof why);
	if (!prog_cfg_valid(&c) || w) {
		printf("%s: prog's defaults: %s\n", tbn_board.name, w ? w : "not valid");
		return 1;
	}
	printf("%s: prog's defaults ok (CS GPIO%d, SCK %d, MOSI %d, MISO %d)\n", tbn_board.name, (int)c.cs, (int)c.sck, (int)c.mosi, (int)c.miso);
	return 0;
}
