/*
 * Toolbench capture on the Raspberry Pi Pico: 16 channels on GPIO0-15
 * (the Pico's pins 1 to 20, less its grounds).
 */

#include "capture.h"

#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
#include "pico/binary_info.h"
bi_decl(bi_program_feature("Channels 0-15: GPIO0-15, with pull-downs"));
#endif

const struct cap_cfg cap_defaults = {
	.channels = CAP_CH16, .first = 0, .pull = CAP_PULL_DOWN, .test = -1, .test_speed = CAP_TEST_1K,
	.ui = 3, .theme = 0,
};
