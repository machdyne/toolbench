/*
 * Toolbench gen on the Raspberry Pi Pico: output A on GPIO0 (pin 1),
 * output B on GPIO2 (pin 4, off), the counter on GPIO5 (pin 7).
 */

#include "gen.h"

#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
#include "pico/binary_info.h"
bi_decl(bi_program_feature("Output A: GPIO0 (pin 1); B: GPIO2 (pin 4); the counter: GPIO5 (pin 7)"));
#endif

const struct gen_cfg gen_defaults = {
	.pin = { 0, 2 }, .hz = { 1000, 10000 }, .duty = { 50, 50 }, .on = { 1, 0 },
	.cnt = 5, .gate = GEN_GATE_1S, .ui = 3, .theme = 0,
};
