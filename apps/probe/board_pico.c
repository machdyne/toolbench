/*
 * Toolbench probe on the Raspberry Pi Pico: the pins Raspberry Pi's own
 * debugprobe firmware uses on a Pico: SWCLK GPIO2 (pin 4), SWDIO GPIO3
 * (pin 5), nRESET GPIO1 (pin 2).
 */

#include "probe.h"

#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
#include "pico/binary_info.h"
bi_decl(bi_program_feature("SWCLK GPIO2 (pin 4), SWDIO GPIO3 (pin 5), nRESET GPIO1 (pin 2)"));
#endif

const struct probe_cfg probe_defaults = {
	.swclk = 2, .swdio = 3, .nreset = 1, .khz = 1000, .ui = 3, .theme = 0,
};
