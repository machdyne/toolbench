/*
 * Toolbench: tbn_boot.h, whether a tool's flash says Toolbelt started it
 * (make -C test). The RP2350's loop of boot blocks as the Pico SDK makes it,
 * then with the block Toolbelt adds (Toolbelt's src/tb_rp2350.h); the
 * RP2040's boot2.
 */

#include <stdio.h>
#include <string.h>
#include "tbn_boot.h"

static int checks, failed;
#define CHECK(c) do { checks++; if (!(c)) { failed++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

#define XIP 0x10000000u
static uint32_t f[0x8000];      /* 128 KB of flash, as words */

/* a block at word w: START, its items, LAST, link (bytes), END */
static void block(uint32_t w, const uint32_t *items, uint32_t n, int32_t link) {
	f[w] = 0xFFFFDED3u;
	memcpy(f + w + 1, items, 4 * n);
	f[w + 1 + n] = 0xFFu | n << 8;
	f[w + 2 + n] = (uint32_t)link;
	f[w + 3 + n] = 0xAB123579u;
}

int main(void) {
	const uint32_t W = sizeof f / 4;
	const uint32_t image_type[1] = { 0x42u | 1u << 8 | 0x1021u << 16 };
	const uint32_t ignored[1] = { 0xFEu | 1u << 8 };
	/* the Pico SDK's: an IMAGE_DEF at 0x138, an end block at the image's end (0x1790) */
	memset(f, 0xFF, sizeof f);
	f[0] = 0x20082000u; f[1] = 0x1000015Du;
	block(0x138 / 4, image_type, 1, 0x1790 - 0x138);
	block(0x1790 / 4, ignored, 1, 0x138 - 0x1790);
	CHECK(!tbn_blocks_name_toolbelt(f, W, XIP));                /* on its own */

	/* Toolbelt's block after it (0x17A4): IMAGE_TYPE, VECTOR_TABLE = its entry table */
	const uint32_t tb[3] = { 0x42u | 1u << 8 | 0x1021u << 16, 0x03u | 2u << 8, XIP + (4u << 20) - 0x20000 };
	block(0x17A4 / 4, tb, 3, 0x138 - 0x17A4);
	f[0x1790 / 4 + 3] = 0x17A4 - 0x1790;                         /* the end block now leads to it */
	CHECK(tbn_blocks_name_toolbelt(f, W, XIP));
	/* on a 16 MB flash, a 1 MB one */
	f[0x17A4 / 4 + 3] = XIP + (16u << 20) - 0x20000;
	CHECK(tbn_blocks_name_toolbelt(f, W, XIP));
	f[0x17A4 / 4 + 3] = XIP + (1u << 20) - 0x20000;
	CHECK(tbn_blocks_name_toolbelt(f, W, XIP));
	/* a VECTOR_TABLE elsewhere: not Toolbelt's */
	f[0x17A4 / 4 + 3] = XIP + 0x1000;
	CHECK(!tbn_blocks_name_toolbelt(f, W, XIP));
	f[0x17A4 / 4 + 3] = XIP + (4u << 20) - 0x20000;
	/* a broken loop, no block at all, a malformed block: no */
	f[0x1790 / 4 + 3] = 0x40;
	CHECK(!tbn_blocks_name_toolbelt(f, W, XIP));
	f[0x1790 / 4 + 3] = 0x17A4 - 0x1790;
	f[0x17A4 / 4 + 6] = 0;                                       /* its END marker */
	CHECK(!tbn_blocks_name_toolbelt(f, W, XIP));
	memset(f, 0xFF, sizeof f);
	CHECK(!tbn_blocks_name_toolbelt(f, W, XIP));
	/* the stub Toolbelt keeps in sector 0 while it copies: a loop of one */
	block(0, tb, 3, 0);
	CHECK(tbn_blocks_name_toolbelt(f, W, XIP));

	/* the RP2040: boot2 jumping to Toolbelt, or not */
	memset(f, 0, 256);
	CHECK(!tbn_boot2_names_toolbelt(f, XIP));
	f[60] = XIP + (2u << 20) - 0x20000;
	CHECK(tbn_boot2_names_toolbelt(f, XIP));
	f[60] = XIP + 0x100;
	CHECK(!tbn_boot2_names_toolbelt(f, XIP));

	printf("tbn_boot tests: %d checks, %d failed\n", checks, failed);
	return failed ? 1 : 0;
}
