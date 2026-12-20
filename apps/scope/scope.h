/*
 * Toolbench scope: the RP2040's ADC as a slow oscilloscope (docs/scope.md).
 * One input at a time (ADC0-3: GPIO26-29), up to 500k samples a second,
 * 12 bits, 0 to 3.3 V; triggers; the waveform drawn on the console itself
 * (Braille dots on a full screen, ASCII elsewhere), and the samples as text
 * on the second serial port. Its settings, kept in flash, and everything
 * that is arithmetic: no hardware in here (the host tests run it).
 */

#ifndef SCOPE_H
#define SCOPE_H

#include <stdint.h>
#include "tbn_form.h"
#include "tbn_board.h"

#define SCOPE_MAGIC 0x31435354u        /* "TSC1" */
#define SCOPE_VERSION 1
#define SCOPE_MV 3300                   /* full scale */
#define SCOPE_SHOWN 1440                /* samples across the screen: 144 dot columns of 10 */
#define SCOPE_TAKEN (2 * SCOPE_SHOWN)   /* samples a capture takes, to find the trigger in */
#define SCOPE_RATES 9

enum { SCOPE_TRIG_AUTO, SCOPE_TRIG_RISING, SCOPE_TRIG_FALLING, SCOPE_TRIG_NONE };
enum { SCOPE_RANGE_FULL, SCOPE_RANGE_FIT };

struct scope_cfg {
	uint32_t magic;
	uint16_t version, size;
	int32_t input;          /* 0-3: ADC0-3 (GPIO26-29) */
	int32_t rate;           /* an index into scope_rate_hz */
	int32_t trig;           /* SCOPE_TRIG_ */
	int32_t level;          /* mV */
	int32_t range;          /* SCOPE_RANGE_ */
	int32_t hold;           /* 1: stop at the last capture */
	uint8_t ui, theme;
	uint8_t pad[2];
};

extern const struct scope_cfg scope_defaults;   /* apps/scope/board_NAME.c */

void scope_cfg_defaults(struct scope_cfg *c);
int scope_cfg_valid(const struct scope_cfg *c);
const char *scope_check(const struct scope_cfg *c, char *buf, int n);
uint32_t scope_rate_hz(int i);
int scope_mv(int raw);          /* a 12-bit reading in mV */

/* the first crossing of the level in [from, to): rising (or falling), with
 * the samples before it below (above) the level less (plus) the hysteresis */
int scope_trigger(const uint16_t *s, int from, int to, int level_raw, int hyst_raw, int rising);

struct scope_meas {
	int min_mv, max_mv, mean_mv;
	double hz;              /* from the crossings of the middle; 0: none found */
};
void scope_measure(const uint16_t *s, int n, uint32_t rate, struct scope_meas *m);

/* rows of the plot of s[0..n): `cols` characters wide, `rows` high, lo_mv at
 * the bottom and hi_mv at the top; Braille (2 x 4 dots a character) or
 * ASCII. Each line is NUL-ended, in `out` lines of `stride` bytes. */
void scope_plot(const uint16_t *s, int n, int lo_mv, int hi_mv, int cols, int rows, int braille,
                char *out, int stride);

/* what the scope is showing */
struct scope_view {
	const uint16_t *s;      /* SCOPE_SHOWN samples, or NULL: none yet */
	int triggered;          /* the window starts at a trigger */
	int waiting;            /* a trigger is set, and none came lately */
	uint32_t frames;
	struct scope_meas m;
};

struct scope_app {
	struct scope_cfg *cfg;
	struct scope_view v;
	int braille;            /* the console shows UTF-8 */
	char page[24 * TBN_LINE];       /* the big view */
	char page_title[80];
};

extern struct tbn_tool scope_tool;
void scope_console_bind(struct scope_cfg *c, const char *version);
void scope_status_lines(void *app, char lines[][TBN_LINE], int max);
/* the big view's text (for tbn_form_page) */
void scope_page(struct scope_app *a);
/* the samples, as the second serial port sends them: a header line and a
 * line a sample (mV); returns the length written (at most max) */
int scope_text_header(const struct scope_app *a, char *out, int max);

#endif
