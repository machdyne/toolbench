/*
 * Toolbench scope on the Raspberry Pi Pico: ADC0-2 are GPIO26-28 (pins 31,
 * 32, 34; pin 33 is the ADC's ground). ADC3 (GPIO29) is the Pico's own
 * VSYS / 3, not on a pin.
 */

#include "scope.h"

#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
#include "pico/binary_info.h"
bi_decl(bi_program_feature("Inputs: GPIO26-28 (pins 31, 32, 34), 0 to 3.3 V; AGND pin 33"));
#endif

const struct scope_cfg scope_defaults = {
	.input = 0, .rate = 2, .trig = SCOPE_TRIG_AUTO, .level = 1650, .range = SCOPE_RANGE_FULL,
	.hold = 0, .ui = 3, .theme = 0,
};
