/*
 * Toolbench capture: its settings and its console's part (capture.h).
 */

#include <stdio.h>
#include <string.h>
#include "capture.h"

static const char *const channels_c[] = { "8", "16", NULL };
static const char *const pull_c[] = { "none", "down", "up", NULL };
static const char *const pull_s[] = { "none", "pull-down", "pull-up", NULL };
static const char *const speed_c[] = { "1k", "10k", "100k", "1m", NULL };
static const char *const speed_s[] = { "1 kHz", "10 kHz", "100 kHz", "1 MHz", NULL };
static const uint32_t speed_hz[] = { 1000, 10000, 100000, 1000000 };

void cap_cfg_defaults(struct cap_cfg *c) {
	*c = cap_defaults;
	c->magic = CAP_MAGIC;
	c->version = CAP_VERSION;
	c->size = sizeof *c;
}

int cap_cfg_valid(const struct cap_cfg *c) {
	return c->magic == CAP_MAGIC && c->version == CAP_VERSION && c->size == sizeof *c &&
	       (c->channels == CAP_CH8 || c->channels == CAP_CH16) && c->first >= 0 && c->first <= 29 &&
	       c->pull >= 0 && c->pull <= 2 && c->test >= -1 && c->test <= 29 &&
	       c->test_speed >= 0 && c->test_speed <= 3;
}

int cap_width(const struct cap_cfg *c) { return c->channels == CAP_CH16 ? 16 : 8; }

uint32_t cap_test_hz(const struct cap_cfg *c) { return speed_hz[c->test_speed & 3]; }

const char *cap_check(const struct cap_cfg *c, char *buf, int n) {
	int w = cap_width(c), last = c->first + w - 1;
	if (last > 29) {
		snprintf(buf, (size_t)n, "%d channels from GPIO%d go past GPIO29", w, c->first);
		return buf;
	}
	for (int g = c->first; g <= last; g++)
		if (tbn_board.reserved >> g & 1) {
			snprintf(buf, (size_t)n, "channel %d would be GPIO%d, the board's own", g - c->first, g);
			return buf;
		}
	if (c->test >= 0 && (tbn_board.reserved >> c->test & 1)) {
		snprintf(buf, (size_t)n, "the test signal's GPIO%d is the board's own", c->test);
		return buf;
	}
	return NULL;
}

/* ---- the console ---- */

static struct cap_app *the(void *app) { return (struct cap_app *)app; }

static const char *check(void *app, char *buf, int n) { return cap_check(the(app)->cfg, buf, n); }

static void rate(char *s, int n, uint32_t hz) {
	if (hz >= 1000000 && hz % 1000000 == 0) snprintf(s, (size_t)n, "%lu MHz", (unsigned long)(hz / 1000000));
	else if (hz >= 1000000) snprintf(s, (size_t)n, "%.2f MHz", hz / 1e6);
	else if (hz >= 1000 && hz % 1000 == 0) snprintf(s, (size_t)n, "%lu kHz", (unsigned long)(hz / 1000));
	else if (hz >= 1000) snprintf(s, (size_t)n, "%.2f kHz", hz / 1e3);
	else snprintf(s, (size_t)n, "%lu Hz", (unsigned long)hz);
}

void cap_status_lines(void *app, char lines[][TBN_LINE], int max) {
	struct cap_app *a = the(app);
	const struct cap_cfg *c = a->cfg;
	const struct cap_status *st = &a->st;
	int w = cap_width(c), row = 0;
	char r[16];
	rate(r, sizeof r, st->rate_hz);
	switch (st->state) {
	case CAP_IDLE:
		snprintf(lines[row++], TBUI_INNER + 1, "Ready. In PulseView: Openbench Logic Sniffer & SUMP, port ACM1.");
		break;
	case CAP_RUNNING:
		snprintf(lines[row++], TBUI_INNER + 1, "Capturing %lu samples at %s.", (unsigned long)st->samples, r);
		break;
	case CAP_WAITING:
		if (st->stages > 1)
			snprintf(lines[row++], TBUI_INNER + 1, "Waiting for the trigger (stage %d of %d), sampling at %s.",
			         st->stage + 1, st->stages, r);
		else
			snprintf(lines[row++], TBUI_INNER + 1, "Waiting for the trigger, sampling at %s.", r);
		break;
	case CAP_FILLING:
		snprintf(lines[row++], TBUI_INNER + 1, "Triggered: capturing the %lu samples after it.", (unsigned long)st->delay);
		break;
	case CAP_SENDING:
		snprintf(lines[row++], TBUI_INNER + 1, "Sending %lu samples to the computer.", (unsigned long)st->samples);
		break;
	case CAP_DONE:
		if (st->trigger_at >= 0)
			snprintf(lines[row++], TBUI_INNER + 1, "Captured %lu samples at %s; the trigger at sample %ld.",
			         (unsigned long)st->samples, r, (long)st->trigger_at);
		else
			snprintf(lines[row++], TBUI_INNER + 1, "Captured %lu samples at %s.", (unsigned long)st->samples, r);
		break;
	}
	if (st->lost && row < max)
		snprintf(lines[row++], TBUI_INNER + 1, "(%lu samples were overwritten: a lower rate or fewer samples)",
		         (unsigned long)st->lost);
	snprintf(lines[row++], TBUI_INNER + 1, "%d channels, GPIO%d-%d; up to %lu samples; up to 100 MHz.",
	         w, (int)c->first, (int)c->first + w - 1, (unsigned long)(CAP_BYTES / (unsigned)(w / 8)));
	/* where each channel is on the board: four to a line */
	for (int ch = 0; ch < w && row < max; ch += 4) {
		char *o = lines[row++];
		o[0] = 0;
		for (int k = ch; k < ch + 4 && k < w; k++) {
			char cell[40];
			int g = (int)c->first + k;
			const char *l = tbn_board.labels && g <= 29 ? tbn_board.labels[g] : NULL;
			snprintf(cell, sizeof cell, "%2d: %-14s", k, l ? l : "");
			if (!l) snprintf(cell, sizeof cell, "%2d: GPIO%-10d", k, g);
			strncat(o, cell, TBUI_INNER - strlen(o));
		}
	}
	if (c->test >= 0 && row < max) {
		int on = c->test >= c->first && c->test < c->first + w;
		char t[24];
		rate(t, sizeof t, cap_test_hz(c));
		if (on) snprintf(lines[row++], TBUI_INNER + 1, "Test signal: %s on GPIO%d, channel %d (no wire needed).",
		                 t, (int)c->test, (int)(c->test - c->first));
		else snprintf(lines[row++], TBUI_INNER + 1, "Test signal: %s on GPIO%d: wire it to a channel.", t, (int)c->test);
	}
}

static struct tbn_field fields[5];

static const char help[] =
	"Toolbench capture: a logic analyzer for PulseView and sigrok.\r\n"
	"In PulseView: Connect to a device, the driver \"Openbench Logic Sniffer &\r\n"
	"SUMP compatibles\", Serial port: the second one (ACM1), Scan, OK.\r\n"
	"sigrok-cli: --driver ols:conn=/dev/ttyACM1\r\n"
	"Channels are consecutive GPIOs from the first pin. Triggers: 0 and 1 on\r\n"
	"any channels, up to four stages one after another.\r\n";

struct tbn_tool cap_tool = {
	.name = "capture",
	.what = "logic analyzer",
	.fields = fields,
	.nfields = 5,
	.help = help,
	.check = check,
	.status_title = "Capture",
	.status = cap_status_lines,
};

void cap_console_bind(struct cap_cfg *c, const char *version) {
	struct tbn_tool *tool = &cap_tool;
	fields[0] = (struct tbn_field){ "channels", "Channels", TBN_CHOICE, (int *)&c->channels, 0, 1, channels_c, NULL, NULL, NULL };
	fields[1] = (struct tbn_field){ "first", "First pin", TBN_PIN, (int *)&c->first, 0, 29, NULL, NULL, NULL, NULL };
	fields[2] = (struct tbn_field){ "pull", "Inputs", TBN_CHOICE, (int *)&c->pull, 0, 2, pull_c, pull_s, NULL, NULL };
	fields[3] = (struct tbn_field){ "test", "Test signal", TBN_PIN, (int *)&c->test, -1, 29, NULL, NULL, NULL, NULL };
	fields[4] = (struct tbn_field){ "testspeed", "Test speed", TBN_CHOICE, (int *)&c->test_speed, 0, 3, speed_c, speed_s, NULL, NULL };
	tool->board = tbn_board.name;
	tool->reserved = tbn_board.reserved;
	tool->labels = tbn_board.labels;
	tool->version = version;
}
