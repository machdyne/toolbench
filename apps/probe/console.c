/*
 * Toolbench probe: its settings and its console's part (probe.h).
 */

#include <stdio.h>
#include <string.h>
#include "probe.h"

static const int32_t khz_steps[] = { 10, 100, 250, 500, 1000, 2000, 4000, 8000, 12000, 16000, 24000, -1 };

void probe_cfg_defaults(struct probe_cfg *c) {
	*c = probe_defaults;
	c->magic = PROBE_MAGIC;
	c->version = PROBE_VERSION;
	c->size = sizeof *c;
}

int probe_cfg_valid(const struct probe_cfg *c) {
	return c->magic == PROBE_MAGIC && c->version == PROBE_VERSION && c->size == sizeof *c &&
	       c->swclk >= 0 && c->swclk <= 29 && c->swdio >= 0 && c->swdio <= 29 &&
	       c->nreset >= -1 && c->nreset <= 29 && c->khz >= PROBE_KHZ_MIN && c->khz <= PROBE_KHZ_MAX;
}

const char *probe_check(const struct probe_cfg *c, char *buf, int n) {
	const int32_t pin[3] = { c->swclk, c->swdio, c->nreset };
	static const char *const role[3] = { "SWCLK", "SWDIO", "nRESET" };
	for (int i = 0; i < 3; i++) {
		if (pin[i] < 0) continue;
		if (tbn_board.reserved >> pin[i] & 1) {
			snprintf(buf, (size_t)n, "%s: GPIO%d is the board's own", role[i], (int)pin[i]);
			return buf;
		}
		for (int j = 0; j < i; j++)
			if (pin[i] == pin[j]) {
				snprintf(buf, (size_t)n, "GPIO%d is both %s and %s", (int)pin[i], role[j], role[i]);
				return buf;
			}
	}
	return NULL;
}

void probe_dpidr_text(uint32_t v, char *s, int n) {
	unsigned designer = (v >> 1) & 0x7FF, version = (v >> 12) & 0xF, part = (v >> 20) & 0xFF, rev = v >> 28;
	const char *who = designer == 0x23B ? "ARM" : designer == 0x093 ? "Raspberry Pi" : NULL;
	char d[16];
	if (!who) { snprintf(d, sizeof d, "designer 0x%03X", designer); who = d; }
	snprintf(s, (size_t)n, "DPIDR 0x%08lX: %s, DPv%u, part 0x%02X, revision %u", (unsigned long)v, who, version, part, rev);
}

/* ---- the console ---- */

static struct probe_app *the(void *app) { return (struct probe_app *)app; }

static const char *check(void *app, char *buf, int n) { return probe_check(the(app)->cfg, buf, n); }

static void pin(char *s, int n, const char *role, int g) {
	const char *l = g >= 0 && tbn_board.labels && g <= 29 ? tbn_board.labels[g] : NULL;
	if (g < 0) snprintf(s, (size_t)n, "%s none", role);
	else if (l) snprintf(s, (size_t)n, "%s %s (GPIO%d)", role, l, g);
	else snprintf(s, (size_t)n, "%s GPIO%d", role, g);
}

void probe_status_lines(void *app, char lines[][TBN_LINE], int max) {
	struct probe_app *a = the(app);
	const struct probe_cfg *c = a->cfg;
	const struct dap_stats *st = a->st;
	int row = 0;
	char p[3][32];
	if (st && st->connected)
		snprintf(lines[row++], TBUI_INNER + 1, "%s: %lu commands, %lu SWD transfers%s.",
		         a->busy ? "Debugging" : "Connected", (unsigned long)st->commands, (unsigned long)st->transfers,
		         st->faults || st->no_acks ? " (some failed)" : "");
	else
		snprintf(lines[row++], TBUI_INNER + 1, "Ready for OpenOCD, probe-rs or pyOCD (CMSIS-DAP v2, SWD).");
	if (st && st->dpidr && row < max) {
		char t[TBUI_INNER + 1];
		probe_dpidr_text(st->dpidr, t, sizeof t);
		snprintf(lines[row++], TBUI_INNER + 1, "The target: %s.", t);
	}
	if (a->last[0] && row < max) snprintf(lines[row++], TBUI_INNER + 1, "%s", a->last);
	pin(p[0], 32, "SWCLK", (int)c->swclk);
	pin(p[1], 32, "SWDIO", (int)c->swdio);
	pin(p[2], 32, "nRESET", (int)c->nreset);
	if (row < max) snprintf(lines[row++], TBUI_INNER + 1, "%s, %s,", p[0], p[1]);
	if (row < max) snprintf(lines[row++], TBUI_INNER + 1, "%s; GND to the target's; 3.3 V.", p[2]);
	if (row < max) {
		if (st && st->hz) snprintf(lines[row++], TBUI_INNER + 1, "SWCLK %lu kHz (as the debugger set it).", (unsigned long)(st->hz / 1000));
		else snprintf(lines[row++], TBUI_INNER + 1, "SWCLK %ld kHz until a debugger sets one.", (long)c->khz);
	}
	if (row < max) snprintf(lines[row++], TBUI_INNER + 1, "openocd -f interface/cmsis-dap.cfg -f target/...; probe-rs list");
	if (row < max && !a->last[0]) snprintf(lines[row++], TBUI_INNER + 1, "`:idcode` reads the target's DPIDR from here.");
}

static int command(void *app, struct tbn_form *f, const char *cmd, const char *arg, enum tbn_act *act) {
	struct probe_app *a = the(app);
	(void)arg;
	*act = TBN_ACT_NONE;
	if (strcmp(cmd, "idcode") && strcmp(cmd, "IDCODE")) return 0;
	char buf[100];
	uint32_t v = 0;
	if (probe_check(a->cfg, buf, sizeof buf)) { tbn_form_message(f, buf, 1); return 1; }
	int r = a->idcode ? a->idcode(&v) : -1;
	if (r < 0) {
		tbn_form_message(f, "a debugger is connected: try again after it", 1);
		return 1;
	}
	if (r == 0) probe_dpidr_text(v, a->last, sizeof a->last);
	else snprintf(a->last, sizeof a->last, "No answer from a target (ACK %d): wiring, power, or a multi-drop target", r);
	tbn_form_message(f, a->last, r != 0);
	tbn_form_status(f);
	return 1;
}

static struct tbn_field fields[4];

static const char help[] =
	"Toolbench probe: a CMSIS-DAP debug probe (SWD) for OpenOCD, probe-rs, pyOCD.\r\n"
	"  openocd -f interface/cmsis-dap.cfg -f target/stm32f1x.cfg\r\n"
	"  probe-rs list; probe-rs run --chip RP2040 firmware.elf\r\n"
	"The first serial port is this console; the debugger finds the probe by USB.\r\n"
	"  idcode         read the target's DPIDR from here\r\n";

struct tbn_tool probe_tool = {
	.name = "probe",
	.what = "debug probe (SWD)",
	.fields = fields,
	.nfields = 4,
	.help = help,
	.check = check,
	.status_title = "CMSIS-DAP",
	.status = probe_status_lines,
	.command = command,
};

void probe_console_bind(struct probe_cfg *c, const char *version) {
	fields[0] = (struct tbn_field){ "swclk", "SWCLK pin", TBN_PIN, (int *)&c->swclk, 0, 29, NULL, NULL, NULL, NULL };
	fields[1] = (struct tbn_field){ "swdio", "SWDIO pin", TBN_PIN, (int *)&c->swdio, 0, 29, NULL, NULL, NULL, NULL };
	fields[2] = (struct tbn_field){ "nreset", "nRESET pin", TBN_PIN, (int *)&c->nreset, -1, 29, NULL, NULL, NULL, NULL };
	fields[3] = (struct tbn_field){ "speed", "Speed", TBN_NUMBER, (int *)&c->khz, PROBE_KHZ_MIN, PROBE_KHZ_MAX, NULL, NULL, khz_steps, "kHz" };
	probe_tool.board = tbn_board.name;
	probe_tool.reserved = tbn_board.reserved;
	probe_tool.labels = tbn_board.labels;
	probe_tool.version = version;
}
