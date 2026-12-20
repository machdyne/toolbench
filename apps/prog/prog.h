/*
 * Toolbench prog: an SPI flash programmer for flashrom (docs/prog.md). Its
 * settings, kept in flash, and its console's part (console.c, with no
 * hardware in it; the host tests run it).
 */

#ifndef PROG_H
#define PROG_H

#include <stdint.h>
#include "tbn_form.h"
#include "tbn_board.h"
#include "serprog.h"

#define PROG_MAGIC 0x31475054u         /* "TPG1" */
#define PROG_VERSION 1
#define PROG_KHZ_MIN 100
#define PROG_KHZ_MAX 24000

struct prog_cfg {
	uint32_t magic;
	uint16_t version, size;
	int32_t cs, sck, mosi, miso;    /* GPIOs */
	int32_t khz;            /* the SPI clock until flashrom sets one */
	uint8_t ui, theme;
	uint8_t pad[2];
};

/* the board's defaults: apps/prog/board_NAME.c */
extern const struct prog_cfg prog_defaults;

void prog_cfg_defaults(struct prog_cfg *c);
int prog_cfg_valid(const struct prog_cfg *c);
const char *prog_check(const struct prog_cfg *c, char *buf, int n);

struct prog_app {
	struct prog_cfg *cfg;
	const struct sp_stats *st;      /* serprog's counts */
	int busy;                       /* flashrom is at work */
	/* the console's `id`: read the chip's JEDEC ID now (the firmware's);
	 * returns 0, or -1 if flashrom is using the chip */
	int (*read_id)(uint8_t id[3]);
	char last[TBUI_INNER + 1];      /* what `id` found */
};

extern struct tbn_tool prog_tool;
void prog_console_bind(struct prog_cfg *c, const char *version);
void prog_status_lines(void *app, char lines[][TBN_LINE], int max);
/* a JEDEC ID's maker, if known ("Winbond"), or NULL */
const char *prog_maker(uint8_t id0);

#endif
