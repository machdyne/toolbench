/*
 * Toolbench prog on the Raspberry Pi Pico: SPI0's usual pins, GPIO16
 * MISO (pin 21), 17 CS (22), 18 SCK (24), 19 MOSI (25).
 */

#include "prog.h"

#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
#include "pico/binary_info.h"
bi_decl(bi_program_feature("GPIO16 MISO, 17 CS, 18 SCK, 19 MOSI (pins 21, 22, 24, 25); 3.3 V"));
#endif

const struct prog_cfg prog_defaults = {
	.cs = 17, .sck = 18, .mosi = 19, .miso = 16, .khz = 8000, .ui = 3, .theme = 0,
};
