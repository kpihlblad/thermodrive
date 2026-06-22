/*
 * persist.h — log-structured persistence in flash.
 *
 * Wear-levelled state store using FOUR reserved 4-kB flash sectors at
 * the top of the QSPI flash.
 *
 * Each record is 32 bytes. With 128 records per sector × 4 sectors we
 * have 512 slots. New writes append into the first free (all-FF) slot;
 * when all sectors are full, the oldest sector is erased and the cycle
 * continues. This gives ~512× the endurance of a "write-then-erase"
 * naive scheme.
 *
 * Why four sectors and not two?
 *
 *   A weird reboot loop — watchdog reset every few seconds, brownout
 *   ping-pong, etc — can write one record per boot. With two sectors
 *   that's 256 boots before forcing the first erase, then one erase
 *   every 256 boots. Four sectors doubles the runway to 512 boots
 *   between erases, so a misbehaving firmware can spin for hours and
 *   still only burn a single erase cycle. Flash cost is 16 KiB out of
 *   2 MiB — utterly negligible.
 *
 * Endurance napkin math: W25Q16 = 100 000 erase cycles per sector.
 * At a pessimistic 100 writes/day → 100 × 512 = 51 200 days/sector =
 * ~140 years. Comfortably longer than the boat.
 *
 * Power-fail atomicity: the four-sector design means there are always
 * three other sectors holding valid records when one is being erased.
 * find_latest() picks the highest-seq valid slot across all four, so a
 * half-erased sector's CRC-failed bytes are silently skipped.
 *
 * Concurrency: writes call flash_safe_execute(), which suspends the
 * other core (if any) and disables IRQs around the flash op. Reads are
 * plain memory reads from XIP and need no synchronisation.
 */

#ifndef THERMODRIVE_PERSIST_H
#define THERMODRIVE_PERSIST_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint16_t last_cutout_rpm;       /* AEO warm-start memory             2 */
    uint32_t brownout_count;        /* lifetime counter                  4 */
    uint32_t total_runtime_min;     /* lifetime counter                  4 */
    uint32_t total_starts;          /* compressor start count            4 */
    uint32_t watchdog_reboots;      /* watchdog-caused boots lifetime    4 */
    uint8_t  reserved[2];           /*                                   2 */
} persist_data_t;                   /*                              total 20 */

/* Load the latest valid record into out. Returns false if no record
 * found yet (fresh flash). */
bool persist_load(persist_data_t *out);

/* Append a new record. Returns false on flash error. Will erase a
 * sector if needed. Blocking, ~3–25 ms (sector erase is the slow case).
 */
bool persist_save(const persist_data_t *in);

#endif
