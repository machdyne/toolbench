/*
 * Toolbench bridge: the UART ports on the hardware (port.c).
 */

#ifndef BR_PORT_H
#define BR_PORT_H

#include "bridge.h"
#include "menu.h"

void port_init(void);
/* run port i as p and q say (stopping what ran before); q->engine OFF stops it */
void port_set(int i, const struct br_port *p, const struct br_plan *q);
/* data both ways, flow control, breaks: call often */
void port_pump(int i, uint32_t now_ms);
/* the computer's DTR and RTS for port i */
void port_lines(int i, int dtr, int rts);
/* a break on port i's TX: ms (0 ends it, 0xFFFF until ended) */
void port_break(int i, uint16_t ms, uint32_t now_ms);
/* bytes in (from the wire), out, errors */
extern struct br_stats port_stats[BR_PORTS];
/* data moved since the last call (for an LED) */
int port_activity(void);

#endif
