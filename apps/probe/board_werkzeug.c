/*
 * Toolbench probe on the Machdyne Werkzeug: SWD on the IO header, where
 * JTAG's TCK and TMS are for machprog and Machdyne's DirtyJTAG fork:
 * SWCLK on IO 1 (GPIO0), SWDIO on IO 4 (GPIO3), nRESET on IO 3 (GPIO2,
 * machprog's RESETN).
 */

#include "probe.h"

#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
#include "pico/binary_info.h"
bi_decl(bi_program_feature("IO header: SWCLK IO 1, nRESET IO 3, SWDIO IO 4; 3.3 V"));
#endif

const struct probe_cfg probe_defaults = {
	.swclk = 0, .swdio = 3, .nreset = 2, .khz = 1000, .ui = 3, .theme = 0,
};
