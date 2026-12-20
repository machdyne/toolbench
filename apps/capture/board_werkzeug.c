/*
 * Toolbench capture on the Machdyne Werkzeug: 8 channels on the PMOD,
 * GPIO12-19 (channel 0 is PMOD 10, the bottom row's last pin; the table in
 * docs/capture.md, and the console, say where each channel is).
 */

#include "capture.h"

#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
#include "pico/binary_info.h"
bi_decl(bi_program_feature("Channels 0-7: the PMOD (GPIO12-19), with pull-downs"));
#endif

const struct cap_cfg cap_defaults = {
	.channels = CAP_CH8, .first = 12, .pull = CAP_PULL_DOWN, .test = -1, .test_speed = CAP_TEST_1K,
	.ui = 3, .theme = 0,
};
