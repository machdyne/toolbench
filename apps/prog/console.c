/*
 * Toolbench prog: its settings and its console's part (prog.h).
 */

#include <stdio.h>
#include <string.h>
#include "prog.h"

static const int32_t khz_steps[] = { 100, 250, 500, 1000, 2000, 4000, 8000, 12000, 16000, 24000, -1 };

void prog_cfg_defaults(struct prog_cfg *c) {
	*c = prog_defaults;
	c->magic = PROG_MAGIC;
	c->version = PROG_VERSION;
	c->size = sizeof *c;
}

int prog_cfg_valid(const struct prog_cfg *c) {
	return c->magic == PROG_MAGIC && c->version == PROG_VERSION && c->size == sizeof *c &&
	       c->cs >= 0 && c->cs <= 29 && c->sck >= 0 && c->sck <= 29 && c->mosi >= 0 && c->mosi <= 29 &&
	       c->miso >= 0 && c->miso <= 29 && c->khz >= PROG_KHZ_MIN && c->khz <= PROG_KHZ_MAX;
}

const char *prog_check(const struct prog_cfg *c, char *buf, int n) {
	const int32_t pin[4] = { c->cs, c->sck, c->mosi, c->miso };
	static const char *const role[4] = { "CS", "SCK", "MOSI", "MISO" };
	for (int i = 0; i < 4; i++) {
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

const char *prog_maker(uint8_t id0) {
	switch (id0) {
	case 0xEF: return "Winbond";
	case 0xC2: return "Macronix";
	case 0x20: return "Micron/ST";
	case 0x9D: return "ISSI";
	case 0xC8: return "GigaDevice";
	case 0x1F: return "Adesto/Atmel";
	case 0x01: return "Spansion/Cypress";
	case 0xBF: return "SST/Microchip";
	case 0x85: return "Puya";
	case 0x68: return "Boya";
	case 0x5E: return "Zbit";
	case 0x0B: return "XTX";
	case 0xA1: return "Fudan";
	default: return NULL;
	}
}

/* ---- the console ---- */

static struct prog_app *the(void *app) { return (struct prog_app *)app; }

static const char *check(void *app, char *buf, int n) { return prog_check(the(app)->cfg, buf, n); }

static void pin(char *s, int n, const char *role, int g) {
	const char *l = tbn_board.labels && g <= 29 ? tbn_board.labels[g] : NULL;
	if (l) snprintf(s, (size_t)n, "%s %s", role, l);
	else snprintf(s, (size_t)n, "%s GPIO%d", role, g);
}

static void id_text(char *s, int n, const uint8_t id[3]) {
	const char *m = prog_maker(id[0]);
	uint32_t size = id[2] >= 0x10 && id[2] <= 0x22 ? 1u << id[2] : 0;
	char sz[24] = "";
	if (size >= 1048576) snprintf(sz, sizeof sz, ", %lu MB?", (unsigned long)(size >> 20));
	else if (size) snprintf(sz, sizeof sz, ", %lu KB?", (unsigned long)(size >> 10));
	if (id[0] == 0xFF || id[0] == 0x00)
		snprintf(s, (size_t)n, "JEDEC ID %02X %02X %02X: no chip answers (wiring, power?)", id[0], id[1], id[2]);
	else
		snprintf(s, (size_t)n, "JEDEC ID %02X %02X %02X (%s%s)", id[0], id[1], id[2], m ? m : "maker unknown", sz);
}

void prog_status_lines(void *app, char lines[][TBN_LINE], int max) {
	struct prog_app *a = the(app);
	const struct prog_cfg *c = a->cfg;
	const struct sp_stats *st = a->st;
	int row = 0;
	char p[4][24];
	if (a->busy) snprintf(lines[row++], TBUI_INNER + 1, "flashrom at work: %lu operations, %lu bytes read, %lu written.",
	                      (unsigned long)st->ops, (unsigned long)st->read, (unsigned long)st->written);
	else if (st && st->ops)
		snprintf(lines[row++], TBUI_INNER + 1, "Ready. So far: %lu operations, %lu bytes read, %lu written.",
		         (unsigned long)st->ops, (unsigned long)st->read, (unsigned long)st->written);
	else
		snprintf(lines[row++], TBUI_INNER + 1, "Ready: flashrom -p serprog:dev=/dev/ttyACM1 (the second port).");
	if (st && st->have_jedec && row < max) {
		char t[TBUI_INNER + 1];
		id_text(t, sizeof t, st->jedec);
		snprintf(lines[row++], TBUI_INNER + 1, "flashrom read %s.", t);
	}
	if (a->last[0] && row < max) snprintf(lines[row++], TBUI_INNER + 1, "%s", a->last);
	pin(p[0], 24, "CS", (int)c->cs);
	pin(p[1], 24, "SCK", (int)c->sck);
	pin(p[2], 24, "MOSI", (int)c->mosi);
	pin(p[3], 24, "MISO", (int)c->miso);
	if (row < max) snprintf(lines[row++], TBUI_INNER + 1, "%s, %s, %s, %s.", p[0], p[1], p[2], p[3]);
	if (row < max) {
		if (st && st->hz) snprintf(lines[row++], TBUI_INNER + 1, "SPI mode 0 at %lu kHz (as flashrom set it); 3.3 V.",
		                           (unsigned long)(st->hz / 1000));
		else snprintf(lines[row++], TBUI_INNER + 1, "SPI mode 0 at %ld kHz until flashrom sets one; 3.3 V.", (long)c->khz);
	}
	if (row < max) snprintf(lines[row++], TBUI_INNER + 1, "The pins are let go (inputs) when flashrom is not using them.");
	if (row < max && !a->last[0]) snprintf(lines[row++], TBUI_INNER + 1, "`:id` reads the chip's JEDEC ID from here.");
}

static int command(void *app, struct tbn_form *f, const char *cmd, const char *arg, enum tbn_act *act) {
	struct prog_app *a = the(app);
	(void)arg;
	*act = TBN_ACT_NONE;
	if (strcmp(cmd, "id") && strcmp(cmd, "ID")) return 0;
	uint8_t id[3];
	char buf[100];
	if (prog_check(a->cfg, buf, sizeof buf)) { tbn_form_message(f, buf, 1); return 1; }
	if (!a->read_id || a->read_id(id)) {
		tbn_form_message(f, "flashrom is using the chip: try again after it", 1);
		return 1;
	}
	id_text(a->last, sizeof a->last, id);
	tbn_form_message(f, a->last, id[0] == 0xFF || id[0] == 0x00);
	tbn_form_status(f);
	return 1;
}

static struct tbn_field fields[5];

static const char help[] =
	"Toolbench prog: an SPI flash programmer for flashrom (serprog).\r\n"
	"  flashrom -p serprog:dev=/dev/ttyACM1                (find the chip)\r\n"
	"  flashrom -p serprog:dev=/dev/ttyACM1 -r backup.bin  (read it)\r\n"
	"  flashrom -p serprog:dev=/dev/ttyACM1,spispeed=8M -w new.bin\r\n"
	"The first serial port is this console; the second is flashrom's.\r\n"
	"  id             read the chip's JEDEC ID from here\r\n";

struct tbn_tool prog_tool = {
	.name = "prog",
	.what = "SPI flash programmer",
	.fields = fields,
	.nfields = 5,
	.help = help,
	.check = check,
	.status_title = "flashrom (serprog)",
	.status = prog_status_lines,
	.command = command,
};

void prog_console_bind(struct prog_cfg *c, const char *version) {
	fields[0] = (struct tbn_field){ "cs", "CS pin", TBN_PIN, (int *)&c->cs, 0, 29, NULL, NULL, NULL, NULL };
	fields[1] = (struct tbn_field){ "sck", "SCK pin", TBN_PIN, (int *)&c->sck, 0, 29, NULL, NULL, NULL, NULL };
	fields[2] = (struct tbn_field){ "mosi", "MOSI pin", TBN_PIN, (int *)&c->mosi, 0, 29, NULL, NULL, NULL, NULL };
	fields[3] = (struct tbn_field){ "miso", "MISO pin", TBN_PIN, (int *)&c->miso, 0, 29, NULL, NULL, NULL, NULL };
	fields[4] = (struct tbn_field){ "speed", "Speed", TBN_NUMBER, (int *)&c->khz, PROG_KHZ_MIN, PROG_KHZ_MAX, NULL, NULL, khz_steps, "kHz" };
	prog_tool.board = tbn_board.name;
	prog_tool.reserved = tbn_board.reserved;
	prog_tool.labels = tbn_board.labels;
	prog_tool.version = version;
}
