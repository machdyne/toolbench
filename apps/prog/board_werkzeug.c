/*
 * Toolbench prog on the Machdyne Werkzeug: the PMOD's top row as a Pmod
 * SPI port (Digilent's Type 2A, from the host's side): pin 1 CS (GPIO19),
 * pin 2 MOSI (GPIO17), pin 3 MISO (GPIO15), pin 4 SCK (GPIO13); 5 GND,
 * 6 3V3. The same pins as machprog's MMOD socket and ldprog.
 */

#include "prog.h"

#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
#include "pico/binary_info.h"
bi_decl(bi_program_feature("PMOD top row (Pmod SPI): 1 CS, 2 MOSI, 3 MISO, 4 SCK; 3.3 V"));
#endif

const struct prog_cfg prog_defaults = {
	.cs = 19, .sck = 13, .mosi = 17, .miso = 15, .khz = 8000, .ui = 3, .theme = 0,
};
