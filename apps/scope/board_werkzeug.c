/*
 * Toolbench scope on the Machdyne Werkzeug: ADC0-3 are GPIO26-29, the IO
 * header's pins 15-18 (pin 19 is GND, 20 is 3V3). ADC0 (IO 15) to start.
 */

#include "scope.h"

#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
#include "pico/binary_info.h"
bi_decl(bi_program_feature("Inputs: IO 15-18 (ADC0-3), 0 to 3.3 V; GND on IO 19"));
#endif

const struct scope_cfg scope_defaults = {
	.input = 0, .rate = 2, .trig = SCOPE_TRIG_AUTO, .level = 1650, .range = SCOPE_RANGE_FULL,
	.hold = 0, .ui = 3, .theme = 0,
};
