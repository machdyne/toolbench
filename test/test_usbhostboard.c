/* Toolbench usbhost: a board's defaults are valid and can run (make -C test) */
#include <stdio.h>
#include "usbhost.h"

int main(void) {
	struct uh_cfg c;
	char why[100];
	uh_cfg_defaults(&c);
	const char *w = uh_check(&c, why, sizeof why);
	if (!uh_cfg_valid(&c) || w) {
		printf("%s: usbhost's defaults: %s\n", tbn_board.name, w ? w : "not valid");
		return 1;
	}
	/* the port's pins are the board's own (no tool may take them) */
	if (!(tbn_board.reserved >> uh_pin_dp & 1) || !(tbn_board.reserved >> (uh_pin_dp - 1) & 1)) {
		printf("%s: usbhost's D+/D- (GPIO%d/%d) are not reserved\n", tbn_board.name, uh_pin_dp, uh_pin_dp - 1);
		return 1;
	}
	printf("%s: usbhost's defaults ok (D+ GPIO%d, VBUS GPIO%d)\n", tbn_board.name, uh_pin_dp, uh_pin_vbus);
	return 0;
}
