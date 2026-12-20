/* Toolbench probe: SWD in PIO (swd.c) */
#ifndef SWD_H
#define SWD_H
#include <stdint.h>
#include "dap.h"
extern const struct dap_io swd_io;
/* the pins (nreset -1: none) and the clock until the host sets one */
void swd_init(int swclk, int swdio, int nreset, uint32_t hz);
int swd_connected(void);
#endif
