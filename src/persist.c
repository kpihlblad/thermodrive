/*
 * persist.c — log-structured flash store. See persist.h for design.
 *
 * Layout: four reserved 4-kB sectors at the very top of the QSPI flash:
 *   Sector 0:  PICO_FLASH_SIZE_BYTES - 4 * SECTOR_SIZE   (128 slots)
 *   Sector 1:  PICO_FLASH_SIZE_BYTES - 3 * SECTOR_SIZE   (128 slots)
 *   Sector 2:  PICO_FLASH_SIZE_BYTES - 2 * SECTOR_SIZE   (128 slots)
 *   Sector 3:  PICO_FLASH_SIZE_BYTES - 1 * SECTOR_SIZE   (128 slots)
 *
 * Each slot is 32 bytes:
 *   off  size  field
 *   0    4     magic       (PERSIST_MAGIC = 0x544D5244 "TDRD")
 *   4    4     seq         (monotonic, increments per write across all sectors)
 *   8    20    persist_data_t (with reserved padding)
 *   28   4     crc32 (over bytes 0..27)
 *
 * An "empty" slot is all 0xFF. A "stale" slot has a valid magic but a
 * lower seq than the highest seq seen. The highest-seq valid slot is
 * the current record.
 *
 * On wraparound (write into the first slot of a freshly-erased sector
 * while another sector still holds the previous highest-seq record),
 * find_latest() still works because the new seq = old_max + 1.
 * In the pathological case of uint32_t seq wrap (~4.3 billion writes,
 * 117 000 years at 100 writes/day) the load would prefer an old record,
 * but this is a correctness curiosity, not a safety hazard.
 */

#include "persist.h"
#include "pico/stdlib.h"
#include "hardware/flash.h"
#include "hardware/sync.h"
#include "pico/flash.h"
#include <string.h>

#define PERSIST_MAGIC          0x544D5244u  /* "TDRD" */
#define SLOT_SIZE              32u
#define SECTOR_SIZE            FLASH_SECTOR_SIZE          /* 4096 */
#define SLOTS_PER_SECTOR       (SECTOR_SIZE / SLOT_SIZE)  /* 128 */
#define PERSIST_NUM_SECTORS    4u

/* Reserve last PERSIST_NUM_SECTORS sectors of flash. PICO_FLASH_SIZE_BYTES
 * is provided by the SDK board header (2 MiB on a stock Pico). */
static inline uint32_t sector_base(unsigned s)
{
    return PICO_FLASH_SIZE_BYTES
         - (PERSIST_NUM_SECTORS - s) * SECTOR_SIZE;
}

/* Pointer in XIP-mapped flash so we can read records directly. */
static const uint8_t *xip(uint32_t off)
{
    return (const uint8_t *)(XIP_BASE + off);
}

/* --- CRC32 (IEEE 802.3 / zip) ------------------------------------------- */

static uint32_t crc32_step(uint32_t crc, uint8_t b)
{
    crc ^= b;
    for (int i = 0; i < 8; i++) {
        crc = (crc >> 1) ^ (0xEDB88320u & -(int32_t)(crc & 1));
    }
    return crc;
}

static uint32_t crc32(const uint8_t *buf, size_t n)
{
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) c = crc32_step(c, buf[i]);
    return c ^ 0xFFFFFFFFu;
}

/* --- Slot helpers ------------------------------------------------------- */

static bool slot_is_blank(const uint8_t *p)
{
    for (unsigned i = 0; i < SLOT_SIZE; i++) if (p[i] != 0xFF) return false;
    return true;
}

static bool slot_is_valid(const uint8_t *p, uint32_t *seq_out,
                          persist_data_t *data_out)
{
    uint32_t magic;
    memcpy(&magic, p + 0, 4);
    if (magic != PERSIST_MAGIC) return false;

    uint32_t stored_crc;
    memcpy(&stored_crc, p + 28, 4);
    if (crc32(p, 28) != stored_crc) return false;

    if (seq_out)  memcpy(seq_out, p + 4, 4);
    if (data_out) memcpy(data_out, p + 8, sizeof(persist_data_t));
    return true;
}

/* Find latest record across all sectors. Returns true if any found. */
static bool find_latest(uint32_t *off_out, uint32_t *seq_out,
                        persist_data_t *data_out)
{
    bool any = false;
    uint32_t best_seq = 0;
    uint32_t best_off = 0;
    persist_data_t best_data = {0};

    for (unsigned s = 0; s < PERSIST_NUM_SECTORS; s++) {
        uint32_t base = sector_base(s);
        for (unsigned i = 0; i < SLOTS_PER_SECTOR; i++) {
            uint32_t off = base + i * SLOT_SIZE;
            const uint8_t *p = xip(off);
            uint32_t seq;
            persist_data_t d;
            if (slot_is_valid(p, &seq, &d)) {
                if (!any || seq > best_seq) {
                    best_seq = seq;
                    best_off = off;
                    best_data = d;
                    any = true;
                }
            }
        }
    }

    if (any) {
        if (off_out)  *off_out  = best_off;
        if (seq_out)  *seq_out  = best_seq;
        if (data_out) *data_out = best_data;
    }
    return any;
}

/* Find first blank slot across all sectors. Returns offset or
 * 0xFFFFFFFF if every slot is occupied. */
static uint32_t find_blank(void)
{
    for (unsigned s = 0; s < PERSIST_NUM_SECTORS; s++) {
        uint32_t base = sector_base(s);
        for (unsigned i = 0; i < SLOTS_PER_SECTOR; i++) {
            uint32_t off = base + i * SLOT_SIZE;
            if (slot_is_blank(xip(off))) return off;
        }
    }
    return 0xFFFFFFFFu;
}

/* Find sector containing the OLDEST (lowest seq) valid record, so we
 * can erase it to make room. If a sector has no valid records, prefer
 * that one. */
static uint32_t find_oldest_sector(void)
{
    uint32_t min_seq[PERSIST_NUM_SECTORS];
    bool     any[PERSIST_NUM_SECTORS];
    for (unsigned s = 0; s < PERSIST_NUM_SECTORS; s++) {
        min_seq[s] = 0xFFFFFFFFu;
        any[s]     = false;
    }

    for (unsigned s = 0; s < PERSIST_NUM_SECTORS; s++) {
        uint32_t base = sector_base(s);
        for (unsigned i = 0; i < SLOTS_PER_SECTOR; i++) {
            uint32_t seq;
            if (slot_is_valid(xip(base + i * SLOT_SIZE), &seq, NULL)) {
                any[s] = true;
                if (seq < min_seq[s]) min_seq[s] = seq;
            }
        }
    }

    /* Prefer any sector with no valid records (already free or partially
     * erased — erasing it is essentially a no-op for the file system). */
    for (unsigned s = 0; s < PERSIST_NUM_SECTORS; s++) {
        if (!any[s]) return sector_base(s);
    }

    /* Otherwise pick the sector with the lowest minimum-seq record. */
    unsigned oldest = 0;
    for (unsigned s = 1; s < PERSIST_NUM_SECTORS; s++) {
        if (min_seq[s] < min_seq[oldest]) oldest = s;
    }
    return sector_base(oldest);
}

/* --- Public API --------------------------------------------------------- */

bool persist_load(persist_data_t *out)
{
    return find_latest(NULL, NULL, out);
}

/* Helpers passed through flash_safe_execute() callback. */

typedef struct {
    uint32_t sector_offset;
} erase_arg_t;

static void do_erase(void *vp)
{
    erase_arg_t *a = vp;
    flash_range_erase(a->sector_offset, SECTOR_SIZE);
}

typedef struct {
    uint32_t offset;
    uint8_t  slot[SLOT_SIZE];
} program_arg_t;

static void do_program(void *vp)
{
    program_arg_t *a = vp;
    /* flash_range_program requires 256-byte aligned offset & length.
     * We round down to the 256-byte page and write a full 256-byte
     * buffer where only our 32-byte slot is non-FF. */
    uint32_t page_off = a->offset & ~(FLASH_PAGE_SIZE - 1);
    uint32_t in_page  = a->offset - page_off;

    uint8_t page[FLASH_PAGE_SIZE];
    memset(page, 0xFF, sizeof(page));
    memcpy(page + in_page, a->slot, SLOT_SIZE);

    flash_range_program(page_off, page, FLASH_PAGE_SIZE);
}

bool persist_save(const persist_data_t *in)
{
    /* Determine next seq number */
    uint32_t prev_seq = 0;
    (void)find_latest(NULL, &prev_seq, NULL);
    uint32_t new_seq = prev_seq + 1;

    /* Find a blank slot, or free up a sector */
    uint32_t off = find_blank();
    if (off == 0xFFFFFFFFu) {
        erase_arg_t ea = { .sector_offset = find_oldest_sector() };
        if (flash_safe_execute(do_erase, &ea, 250) != PICO_OK) return false;
        off = find_blank();
        if (off == 0xFFFFFFFFu) return false;  /* shouldn't happen */
    }

    /* Assemble the slot */
    program_arg_t pa = { .offset = off };
    memset(pa.slot, 0, SLOT_SIZE);
    uint32_t magic = PERSIST_MAGIC;
    memcpy(pa.slot + 0, &magic,   4);
    memcpy(pa.slot + 4, &new_seq, 4);
    memcpy(pa.slot + 8, in, sizeof(persist_data_t));
    uint32_t c = crc32(pa.slot, 28);
    memcpy(pa.slot + 28, &c, 4);

    return flash_safe_execute(do_program, &pa, 250) == PICO_OK;
}
