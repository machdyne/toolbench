/*
 * Toolbench: what every tool on the board shares (docs/apps.md).
 *
 * Settings: one 4 KB flash sector at TBN_STORE_OFF, declared to Toolbelt
 * (binary info) so it keeps it while other apps run. Inside the smallest
 * active area Toolbelt has (256 KB, on a 1 MB flash), after the tool's
 * code: a tool must stay under 252 KB.
 */

#ifndef TBN_H
#define TBN_H

#include <stdint.h>
#include <stdbool.h>

#define TBN_STORE_OFF 0x3F000u
#define TBN_STORE_SIZE 0x1000u

/* the settings kept (magic: the tool's own), or false (none, or damaged) */
bool tbn_store_load(uint32_t magic, void *buf, uint32_t n);
/* keep them: false if they do not fit */
bool tbn_store_save(uint32_t magic, const void *buf, uint32_t n);

/* started by Toolbelt? (RP2040: its flash set-up code jumps to Toolbelt;
 * RP2350: its boot blocks lead to Toolbelt's) */
bool tbn_toolbelt_present(void);
/* back to Toolbelt's menu (without Toolbelt: a restart) */
void tbn_back_to_toolbelt(void);
/* the chip's own bootloader (its USB drive) */
void tbn_bootloader(void);

#endif
