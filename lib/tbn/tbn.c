/*
 * Toolbench: settings, Toolbelt, the bootloader (tbn.h).
 */

#include <string.h>
#include "pico/stdlib.h"
#include "pico/binary_info.h"
#include "pico/bootrom.h"
#include "hardware/flash.h"
#include "hardware/sync.h"
#include "hardware/watchdog.h"
#include "hardware/structs/watchdog.h"
#include "hardware/regs/addressmap.h"
#include "tbn.h"
#include "tbn_boot.h"

bi_decl(bi_block_device(BINARY_INFO_MAKE_TAG('T', 'B'), "Toolbench settings",
                        XIP_BASE + TBN_STORE_OFF, TBN_STORE_SIZE, NULL,
                        BINARY_INFO_BLOCK_DEV_FLAG_READ | BINARY_INFO_BLOCK_DEV_FLAG_WRITE |
                        BINARY_INFO_BLOCK_DEV_FLAG_PT_NONE));

struct head { uint32_t magic, len, crc, inv; };

static uint32_t crc32(const uint8_t *p, uint32_t n) {
	uint32_t c = 0xFFFFFFFFu;
	while (n--) {
		c ^= *p++;
		for (int k = 0; k < 8; k++) c = c >> 1 ^ (0xEDB88320u & -(c & 1));
	}
	return ~c;
}

bool tbn_store_load(uint32_t magic, void *buf, uint32_t n) {
	const struct head *h = (const struct head *)(XIP_BASE + TBN_STORE_OFF);
	const uint8_t *data = (const uint8_t *)(h + 1);
	if (h->magic != magic || h->len != n || h->inv != ~h->crc || n > TBN_STORE_SIZE - sizeof *h) return false;
	if (crc32(data, n) != h->crc) return false;
	memcpy(buf, data, n);
	return true;
}

/* where the settings are in the flash chip. On the RP2350 an app can run
 * mapped: the boot ROM shows the flash region it was started from at
 * XIP_BASE (QMI address translation), but erasing and programming take the
 * chip's own addresses. Unmapped (started on its own), the two are equal. */
static uint32_t store_storage_off(void) {
#if defined(PICO_RP2350) && PICO_RP2350
	/* the chip's address, in XIP terms (XIP_BASE + its offset) */
	intptr_t a = rom_flash_runtime_to_storage_addr(XIP_BASE + TBN_STORE_OFF);
	if (a >= (intptr_t)XIP_BASE) return (uint32_t)a - XIP_BASE;
#endif
	return TBN_STORE_OFF;
}

bool tbn_store_save(uint32_t magic, const void *buf, uint32_t n) {
	static uint8_t page[TBN_STORE_SIZE];
	if (n > TBN_STORE_SIZE - sizeof(struct head)) return false;
	struct head h = { magic, n, crc32(buf, n), 0 };
	h.inv = ~h.crc;
	memset(page, 0xFF, sizeof page);
	memcpy(page, &h, sizeof h);
	memcpy(page + sizeof h, buf, n);
	uint32_t len = (sizeof h + n + FLASH_PAGE_SIZE - 1) & ~(FLASH_PAGE_SIZE - 1);
	uint32_t off = store_storage_off();
	uint32_t irq = save_and_disable_interrupts();
	flash_range_erase(off, TBN_STORE_SIZE);
	flash_range_program(off, page, len);
	restore_interrupts(irq);
	return memcmp((const void *)(XIP_BASE + TBN_STORE_OFF), page, len) == 0;
}

bool tbn_toolbelt_present(void) {
#if defined(PICO_RP2350) && PICO_RP2350
	return tbn_blocks_name_toolbelt((const uint32_t *)XIP_BASE, (16u << 20) / 4, XIP_BASE);
#else
	return tbn_boot2_names_toolbelt((const uint32_t *)XIP_BASE, XIP_BASE);
#endif
}

void tbn_back_to_toolbelt(void) {
	watchdog_hw->scratch[0] = 0x544D4E55;           /* "UNMT": Toolbelt's menu, held open */
	watchdog_hw->scratch[1] = ~0x544D4E55u;
	watchdog_hw->ctrl = WATCHDOG_CTRL_TRIGGER_BITS;
	for (;;) tight_loop_contents();
}

void tbn_bootloader(void) {
	reset_usb_boot(0, 0);
}
