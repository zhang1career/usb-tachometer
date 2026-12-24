#ifndef USB_TACH_CALSTORE_H
#define USB_TACH_CALSTORE_H

#include <stdint.h>

/*
 * A-CAL-ROM-3 wear strategy (CH552E DataFlash 0xC000, 128 B):
 * - 4 append-only slots x 11 B; tail of DataFlash reserved unused.
 * - Content unchanged vs latest valid record: no write (write=0).
 * - Otherwise append at (best_slot+1)%SLOT_N with seq+1; per-byte write only if
 *   byte differs from ROM read (no full-sector erase).
 * - Load picks highest valid seq (u16 wrap-safe); bad checksum skips slot.
 */

/* Written by wire (stack-auto); read by calstore (no stack-auto). No int32 args. */
extern __xdata int32_t g_calstore_req_sm;
extern __xdata int32_t g_calstore_req_oc;

/* Filled by calstore_load; read by main/tach without cross-module pointers. */
extern __xdata int32_t g_calstore_loaded_sm;
extern __xdata int32_t g_calstore_loaded_oc;

#define CALSTORE_MAGIC      0xC5U
#define CALSTORE_VERSION    0x01U
#define CALSTORE_SLOT_COUNT 4U
#define CALSTORE_REC_LEN    11U

#define CALSTORE_OFFSET_MIN (-100000)
#define CALSTORE_OFFSET_MAX 100000

#define CALSTORE_PERSIST_NONE 0U
#define CALSTORE_PERSIST_ROM  1U

void calstore_load(void);

/* Returns 0 ok; 1 rom_write fail. Uses g_calstore_req_sm/oc. */
uint8_t calstore_commit_req(void);

uint8_t calstore_last_write_done(void);

uint8_t calstore_persisted(void);
uint16_t calstore_seq(void);

#endif