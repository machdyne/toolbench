/*
 * Toolbench gen on the Machdyne Werkzeug: output A on PMOD 1 (GPIO19),
 * output B on PMOD 2 (GPIO17, off), the counter on PMOD 3 (GPIO15): a
 * wire from PMOD 1 to PMOD 3 measures output A.
 */

#include "gen.h"

#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
#include "pico/binary_info.h"
bi_decl(bi_program_feature("Output A: PMOD 1; output B: PMOD 2; the counter: PMOD 3"));
#endif

const struct gen_cfg gen_defaults = {
	.pin = { 19, 17 }, .hz = { 1000, 10000 }, .duty = { 50, 50 }, .on = { 1, 0 },
	.cnt = 15, .gate = GEN_GATE_1S, .ui = 3, .theme = 0,
};
