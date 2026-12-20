/*
 * Toolbench probe: a CMSIS-DAP debug probe (SWD) for OpenOCD, probe-rs and
 * pyOCD (docs/probe.md). Its settings, kept in flash, and its console's
 * part (console.c, with no hardware in it; the host tests run it).
 */

#ifndef PROBE_H
#define PROBE_H

#include <stdint.h>
#include "tbn_form.h"
#include "tbn_board.h"
#include "dap.h"

#define PROBE_MAGIC 0x31425054u        /* "TPB1" */
#define PROBE_VERSION 1
#define PROBE_KHZ_MIN 10
#define PROBE_KHZ_MAX 24000

struct probe_cfg {
	uint32_t magic;
	uint16_t version, size;
	int32_t swclk, swdio, nreset;   /* GPIOs; nreset -1: none */
	int32_t khz;            /* SWCLK until the host sets one */
	uint8_t ui, theme;
	uint8_t pad[2];
};

/* the board's defaults: apps/probe/board_NAME.c */
extern const struct probe_cfg probe_defaults;

void probe_cfg_defaults(struct probe_cfg *c);
int probe_cfg_valid(const struct probe_cfg *c);
const char *probe_check(const struct probe_cfg *c, char *buf, int n);

struct probe_app {
	struct probe_cfg *cfg;
	const struct dap_stats *st;
	int busy;               /* the debugger is at work */
	/* the console's `idcode`: read the target's DPIDR now; returns 0 and
	 * the value, or -1 (a debugger is connected), or the ACK it got */
	int (*idcode)(uint32_t *dpidr);
	char last[TBUI_INNER + 1];
};

extern struct tbn_tool probe_tool;
void probe_console_bind(struct probe_cfg *c, const char *version);
void probe_status_lines(void *app, char lines[][TBN_LINE], int max);
/* a DPIDR, in words: "ARM, DPv1, part 0xBC" */
void probe_dpidr_text(uint32_t v, char *s, int n);

#endif
