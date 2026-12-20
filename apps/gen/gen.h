/*
 * Toolbench gen: a signal generator and frequency counter (docs/gen.md).
 * Two outputs, each a PWM slice's square wave (any frequency from 8 Hz to
 * half of clk_sys, any duty), and a counter on a PWM slice's B input
 * (frequency, period, duty). Its settings, kept in flash, the console's
 * part, and the arithmetic: no hardware in here (the host tests run it).
 */

#ifndef GEN_H
#define GEN_H

#include <stdint.h>
#include "tbn_form.h"
#include "tbn_board.h"

#define GEN_MAGIC 0x314E4754u          /* "TGN1" */
#define GEN_VERSION 1
/* a PWM slice's slowest (clk_sys / 255.9 / 65536) and fastest (clk_sys / 2),
 * in whole Hz: clk_sys is 125 MHz on the RP2040, 150 MHz on the RP2350 */
#if defined(PICO_RP2350) && PICO_RP2350
#define GEN_HZ_MIN 9
#define GEN_HZ_MAX 75000000
#define GEN_RANGE_TEXT "9 Hz to 75 MHz"
#define GEN_COUNT_MAX_TEXT "about 75 MHz"
#else
#define GEN_HZ_MIN 8
#define GEN_HZ_MAX 62500000
#define GEN_RANGE_TEXT "8 Hz to 62.5 MHz"
#define GEN_COUNT_MAX_TEXT "about 60 MHz"
#endif

enum { GEN_GATE_100MS, GEN_GATE_1S, GEN_GATE_10S };

struct gen_cfg {
	uint32_t magic;
	uint16_t version, size;
	int32_t pin[2];         /* outputs A and B: GPIOs, or -1 */
	int32_t hz[2];
	int32_t duty[2];        /* percent */
	int32_t on[2];          /* 1: running */
	int32_t cnt;            /* the counter's input: an odd GPIO (a PWM B input), or -1 */
	int32_t gate;           /* GEN_GATE_ */
	uint8_t ui, theme;
	uint8_t pad[2];
};

/* the board's defaults: apps/gen/board_NAME.c */
extern const struct gen_cfg gen_defaults;

void gen_cfg_defaults(struct gen_cfg *c);
int gen_cfg_valid(const struct gen_cfg *c);
const char *gen_check(const struct gen_cfg *c, char *buf, int n);
uint32_t gen_gate_ms(const struct gen_cfg *c);

/* a PWM slice's settings for a frequency and duty */
struct gen_pwm {
	uint32_t div16;         /* the divider in 1/16ths (16 .. 4095) */
	uint32_t top;           /* the wrap value: a period is top + 1 counts */
	uint32_t level;         /* counts high */
	double hz;              /* what that gives */
	double duty;            /* percent */
};
void gen_pwm_plan(uint32_t sys_hz, uint32_t hz, uint32_t duty, struct gen_pwm *p);

/* what the counter measured */
struct gen_count {
	int have;               /* 0: nothing yet */
	double hz;              /* rising edges / the gate's time */
	double duty;            /* percent of the time high (-1: not measured) */
	uint32_t gates;
};

struct gen_app {
	struct gen_cfg *cfg;
	uint32_t sys_hz;
	struct gen_count count;
};

extern struct tbn_tool gen_tool;
void gen_console_bind(struct gen_cfg *c, const char *version);
void gen_status_lines(void *app, char lines[][TBN_LINE], int max);
/* a frequency in words: "1.000 kHz", "62.5 MHz" */
void gen_hz_text(double hz, char *s, int n);

#endif
