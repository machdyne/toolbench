/*
 * Toolbench bridge: the console on ACM0 (docs/bridge.md). A state machine
 * with no hardware in it, like Toolbelt's menu: the firmware feeds it time,
 * bytes and a terminal opening, and does what it returns. The screen is
 * Toolbelt's (lib/tbui): ui = auto, themes, the same keys where they mean
 * the same.
 */

#ifndef BR_MENU_H
#define BR_MENU_H

#include "bridge.h"
#include "tbui.h"

enum br_act {
	BR_ACT_NONE,
	BR_ACT_APPLY,           /* the settings of port m->changed (-1: all) changed: run them */
	BR_ACT_SAVE,            /* keep the settings (flash) */
	BR_ACT_LOAD,            /* back to the kept settings */
	BR_ACT_DEFAULTS,        /* the board's defaults (not kept until SAVE) */
	BR_ACT_TOOLBELT,        /* back to Toolbelt's menu */
	BR_ACT_BOOTLOADER,      /* the RP2040's own bootloader */
};

struct br_stats { uint32_t in, out, errors; };

#define BR_FIELDS 12
#define BR_MENU_BURST_MS 120

struct br_menu {
	struct tbui t;
	void (*out)(void *ctx, const char *s);
	void *ctx;
	struct br_cfg *cfg;
	const struct br_board *board;
	const struct br_stats *stats;   /* BR_PORTS of them, or NULL */
	const char *version;
	int toolbelt;           /* started by Toolbelt: T goes back */
	struct br_plan plan[BR_PORTS];
	int want;               /* tbui ui wanted (cfg->ui, or the ui command's) */
	int port, focus, field; /* the chosen port; focus 0 the ports, 1 its settings */
	char num[12];           /* a number being typed into a field */
	int nnum;
	char line[80];
	int nline;
	int pending;            /* a hotkey waiting to see if more keys follow */
	uint32_t pending_ms;
	int prev;
	char msg[100];
	int msg_err;
	const char *page_title, *page;
	int page_top;
	unsigned dirty;
	uint32_t stats_ms;
	struct br_stats shown[BR_PORTS];
	char title[64];
	int changed;            /* BR_ACT_APPLY: which port, -1 all */
};

void br_menu_init(struct br_menu *m, struct br_cfg *cfg, const struct br_board *board,
                  const struct br_stats *stats, const char *version, int toolbelt,
                  void (*out)(void *ctx, const char *s), void *ctx);
void br_menu_terminal(struct br_menu *m);       /* a terminal opened the console */
enum br_act br_menu_key(struct br_menu *m, char c);
enum br_act br_menu_tick(struct br_menu *m, uint32_t ms);
/* the settings changed elsewhere (the computer's line settings, a load): draw them */
void br_menu_changed(struct br_menu *m);
void br_menu_message(struct br_menu *m, const char *text, int err);
/* the screen gone (before the bootloader or Toolbelt) */
void br_menu_leave(struct br_menu *m);

#endif
