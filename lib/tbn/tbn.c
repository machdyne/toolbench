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

bool tbn_store_save(uint32_t magic, const void *buf, uint32_t n) {
	static uint8_t page[TBN_STORE_SIZE];
	if (n > TBN_STORE_SIZE - sizeof(struct head)) return false;
	struct head h = { magic, n, crc32(buf, n), 0 };
	h.inv = ~h.crc;
	memset(page, 0xFF, sizeof page);
	memcpy(page, &h, sizeof h);
	memcpy(page + sizeof h, buf, n);
	uint32_t len = (sizeof h + n + FLASH_PAGE_SIZE - 1) & ~(FLASH_PAGE_SIZE - 1);
	uint32_t irq = save_and_disable_interrupts();
	flash_range_erase(TBN_STORE_OFF, TBN_STORE_SIZE);
	flash_range_program(TBN_STORE_OFF, page, len);
	restore_interrupts(irq);
	return memcmp((const void *)(XIP_BASE + TBN_STORE_OFF), page, len) == 0;
}

bool tbn_toolbelt_present(void) {
	const uint32_t *boot2 = (const uint32_t *)XIP_BASE;
	for (int i = 0; i < 63; i++)
		for (uint32_t mb = 1; mb <= 16; mb *= 2)
			if (boot2[i] == XIP_BASE + (mb << 20) - 0x20000) return true;
	return false;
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
