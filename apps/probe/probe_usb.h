/* Toolbench probe: the DAP interface's packets (usb.c) */
#ifndef PROBE_USB_H
#define PROBE_USB_H
#include <stdint.h>
#include "dap.h"
/* the next command packet into buf (DAP_PACKET bytes), its length; -1: none */
int probe_usb_command(uint8_t *buf);
int probe_usb_can_respond(void);
void probe_usb_respond(const uint8_t *buf, int n);
void probe_serial(char *s, int n);
#endif
