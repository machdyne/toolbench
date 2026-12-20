/*
 * Toolbench capture: a logic analyzer (docs/capture.md). Its settings,
 * kept in flash, and its console's part: the settings form and the status
 * (console.c, with no hardware in it; the host tests run it).
 */

#ifndef CAPTURE_H
#define CAPTURE_H

#include <stdint.h>
#include "tbn_form.h"
#include "tbn_board.h"
#include "sump.h"

#define CAP_MAGIC 0x31504354u          /* "TCP1" */
#define CAP_VERSION 1

#ifndef CAP_BYTES
#if defined(PICO_RP2350) && PICO_RP2350
#define CAP_BYTES (448u * 1024u)        /* the sample memory: of the RP2350's 520 KB */
#else
#define CAP_BYTES (192u * 1024u)        /* the sample memory: of the RP2040's 264 KB */
#endif
#endif
#define CAP_GUARD 4096u                 /* samples kept free in the ring while a trigger is armed */
#define CAP_MAX_RATE 100000000u         /* without a trigger (docs/capture.md) */

enum { CAP_CH8, CAP_CH16 };
enum { CAP_PULL_NONE, CAP_PULL_DOWN, CAP_PULL_UP };
enum { CAP_TEST_1K, CAP_TEST_10K, CAP_TEST_100K, CAP_TEST_1M };

struct cap_cfg {
	uint32_t magic;
	uint16_t version, size;
	int32_t channels;       /* CAP_CH8, CAP_CH16 */
	int32_t first;          /* channel 0's GPIO; the others follow it */
	int32_t pull;           /* CAP_PULL_ */
	int32_t test;           /* the test signal's GPIO, or -1 */
	int32_t test_speed;     /* CAP_TEST_ */
	uint8_t ui, theme;
	uint8_t pad[2];
};

/* the board's defaults: apps/capture/board_NAME.c */
extern const struct cap_cfg cap_defaults;

void cap_cfg_defaults(struct cap_cfg *c);
int cap_cfg_valid(const struct cap_cfg *c);
int cap_width(const struct cap_cfg *c);         /* 8 or 16 */
uint32_t cap_test_hz(const struct cap_cfg *c);
/* why the settings cannot run, or NULL */
const char *cap_check(const struct cap_cfg *c, char *buf, int n);

/* what the capture is doing, for the status box */
enum cap_state { CAP_IDLE, CAP_RUNNING, CAP_WAITING, CAP_FILLING, CAP_SENDING, CAP_DONE };

struct cap_status {
	enum cap_state state;
	uint32_t samples, delay, rate_hz;
	int stages, stage;      /* trigger stages; the one being waited for */
	int64_t trigger_at;     /* the trigger's sample in the window, or -1 */
	uint32_t lost;          /* samples overwritten before they went */
	uint32_t captures;
};

struct cap_app {
	struct cap_cfg *cfg;
	struct cap_status st;
};

extern struct tbn_tool cap_tool;
/* the console's fields point into these settings */
void cap_console_bind(struct cap_cfg *c, const char *version);
void cap_status_lines(void *app, char lines[][TBN_LINE], int max);

#endif
