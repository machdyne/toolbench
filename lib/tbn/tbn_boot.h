/*
 * Toolbench: was this tool started by Toolbelt? What its flash says
 * (tbn_toolbelt_present). Portable, so the host tests use it too.
 *
 * Toolbelt sits in the top 128 KB of a flash of 1 to 16 MB. On the RP2040
 * the tool's flash set-up code (boot2) jumps there. On the RP2350 the boot
 * ROM's loop of blocks, from the first in the first 4 KB, has one whose
 * VECTOR_TABLE item names Toolbelt's entry table there (Toolbelt's
 * src/tb_rp2350.h).
 */

#ifndef TBN_BOOT_H
#define TBN_BOOT_H

#include <stdint.h>
#include <stdbool.h>

static inline bool tbn_toolbelt_addr(uint32_t a, uint32_t xip_base) {
	for (uint32_t mb = 1; mb <= 16; mb *= 2)
		if (a == xip_base + (mb << 20) - 0x20000) return true;
	return false;
}

/* RP2040: f, the flash's first 256 bytes */
static inline bool tbn_boot2_names_toolbelt(const uint32_t *f, uint32_t xip_base) {
	for (int i = 0; i < 63; i++)
		if (tbn_toolbelt_addr(f[i], xip_base)) return true;
	return false;
}

/* RP2350: f, the flash (words), up to `words` of it */
static inline bool tbn_blocks_name_toolbelt(const uint32_t *f, uint32_t words, uint32_t xip_base) {
	int first = -1;
	for (uint32_t i = 0; i < 1024 && i < words; i++)
		if (f[i] == 0xFFFFDED3u) { first = (int)i; break; }
	if (first < 0) return false;
	uint32_t at = (uint32_t)first;
	for (int k = 0; k < 8; k++) {
		const uint32_t *b = f + at;
		uint32_t i = 1;
		bool names = false;
		while (i < 160 && at + i + 2 < words && (b[i] & 0xFF) != 0xFF) {
			uint32_t type = b[i] & 0xFF;
			uint32_t size = (type & 0x80) ? (b[i] >> 8 & 0xFFFF) : (b[i] >> 8 & 0xFF);
			if (!size) return false;
			if (type == 0x03 && size == 2 && tbn_toolbelt_addr(b[i + 1], xip_base)) names = true;
			i += size;
		}
		/* a whole block (as the boot ROM checks it) */
		if (i >= 160 || at + i + 2 >= words || (b[i] >> 8 & 0xFFFF) != i - 1 || b[i + 2] != 0xAB123579u)
			return false;
		if (names) return true;
		at += (uint32_t)((int32_t)b[i + 1] / 4);
		if (at == (uint32_t)first || at >= words || f[at] != 0xFFFFDED3u) return false;
	}
	return false;
}

#endif
