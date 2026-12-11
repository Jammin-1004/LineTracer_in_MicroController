#include "run70.h"
#include <string.h>
#include <stddef.h>
#include "pico/stdlib.h"
#include "hardware/flash.h"
#include "hardware/sync.h"
#include "hardware/regs/addressmap.h"

/* Two 64 KB slots at the end of flash. A run is written to the slot that does
 * not hold the latest completed run; its header page is written last. */
#define SLOT_BYTES (64u * 1024u)
#define FIRST_SLOT (PICO_FLASH_SIZE_BYTES - 2u * SLOT_BYTES)
#define FORMAT_VERSION 3u
#define LOG_MAGIC 0x30375254u
_Static_assert(FLASH_PAGE_SIZE + MAX_RECORDS * sizeof(RunSample) <= SLOT_BYTES, "run too big");
_Static_assert(FIRST_SLOT % FLASH_SECTOR_SIZE == 0 && SLOT_BYTES % FLASH_SECTOR_SIZE == 0, "slot alignment");
extern const char __flash_binary_end;

typedef struct {
    uint32_t magic, version, generation, count, data_crc, header_crc;
} Header;

static uint32_t crc_step(uint32_t crc, const void *data, size_t size)
{
    const uint8_t *bytes = data;
    while (size--) {
        crc ^= *bytes++;
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ ((0u - (crc & 1u)) & 0xedb88320u);
    }
    return crc;
}

static uint32_t crc32(const void *data, size_t size)
{
    return ~crc_step(UINT32_MAX, data, size);
}

static uint32_t slot_offset(unsigned slot)
{
    return FIRST_SLOT + slot * SLOT_BYTES;
}

static RunLog read_slot(unsigned slot)
{
    const uint8_t *base = (const uint8_t *)(uintptr_t)(XIP_BASE + slot_offset(slot));
    Header h;
    memcpy(&h, base, sizeof(h));
    if (h.magic != LOG_MAGIC || h.version != FORMAT_VERSION ||
        h.count < 2 || h.count > MAX_RECORDS ||
        h.header_crc != crc32(&h, offsetof(Header, header_crc)))
        return (RunLog){0};
    const RunSample *data = (const RunSample *)(base + FLASH_PAGE_SIZE);
    if (data[h.count - 1].elapsed_us < RUN_US ||
        crc32(data, h.count * sizeof(*data)) != h.data_crc)
        return (RunLog){0};
    return (RunLog){data, h.count, h.generation};
}

RunLog log_latest(void)
{
    RunLog a = read_slot(0), b = read_slot(1);
    if (!a.count || (b.count && (int32_t)(b.generation - a.generation) > 0))
        return b;
    return a;
}

static unsigned next_slot(RunLog latest)
{
    return latest.samples ==
        (const RunSample *)(uintptr_t)(XIP_BASE + FIRST_SLOT + FLASH_PAGE_SIZE) ? 1u : 0u;
}

/* A run cut off before RUN_US has no header page, but its full data pages are
 * there and newer than the latest completed run. */
RunLog log_unfinished(void)
{
    const RunLog latest = log_latest();
    const uint8_t *base = (const uint8_t *)(uintptr_t)(XIP_BASE + slot_offset(next_slot(latest)));
    for (unsigned i = 0; i < FLASH_PAGE_SIZE; ++i)
        if (base[i] != 0xffu) return (RunLog){0};
    const RunSample *data = (const RunSample *)(base + FLASH_PAGE_SIZE);
    uint32_t count = 0;
    while (count < MAX_RECORDS) {
        const RunSample *s = &data[count];
        const uint32_t before = count ? data[count - 1].elapsed_us : 0u;
        if ((s->track & ~(TRACK_MEM_FLAG | TRACK_START_FLAG)) > 3u || s->drive > STRAIGHTEN_COMMAND ||
            (count && s->elapsed_us <= before) || s->elapsed_us - before >= 1000000u)
            break;
        ++count;
    }
    return count < 2 ? (RunLog){0} : (RunLog){data, count, latest.generation + 1u};
}

enum { ROWS_PER_PAGE = FLASH_PAGE_SIZE / sizeof(RunSample) };
_Static_assert(ROWS_PER_PAGE * sizeof(RunSample) == FLASH_PAGE_SIZE, "page alignment");
static struct {
    uint32_t base, generation, count, crc;
    RunSample page[ROWS_PER_PAGE];
} writer;

/* Erases the slot before driving starts. */
bool log_begin(void)
{
    if ((uintptr_t)&__flash_binary_end > XIP_BASE + FIRST_SLOT) return false;
    RunLog previous = log_latest();
    writer.base = slot_offset(next_slot(previous));
    writer.generation = previous.generation + 1u;
    writer.count = 0;
    writer.crc = UINT32_MAX;
    const uint32_t irq = save_and_disable_interrupts();
    flash_range_erase(writer.base, SLOT_BYTES);
    restore_interrupts(irq);
    return true;
}

static bool program_page(uint32_t offset, const void *page)
{
    const uint32_t irq = save_and_disable_interrupts();
    flash_range_program(offset, page, FLASH_PAGE_SIZE);
    restore_interrupts(irq);
    return memcmp((const void *)(uintptr_t)(XIP_BASE + offset), page, FLASH_PAGE_SIZE) == 0;
}

bool log_append(RunSample sample)
{
    if (writer.count >= MAX_RECORDS) return false;
    const unsigned index = writer.count % ROWS_PER_PAGE;
    writer.page[index] = sample;
    writer.crc = crc_step(writer.crc, &sample, sizeof(sample));
    ++writer.count;
    const bool last = sample.elapsed_us >= RUN_US;
    if (index + 1 == ROWS_PER_PAGE || last) {
        const size_t used = (index + 1u) * sizeof(sample);
        memset((uint8_t *)writer.page + used, 0xff, FLASH_PAGE_SIZE - used);
        const uint32_t page_no = (writer.count - 1u) / ROWS_PER_PAGE;
        if (!program_page(writer.base + (page_no + 1u) * FLASH_PAGE_SIZE, writer.page))
            return false;
    }
    if (last) {
        Header h = {LOG_MAGIC, FORMAT_VERSION, writer.generation, writer.count, ~writer.crc, 0};
        h.header_crc = crc32(&h, offsetof(Header, header_crc));
        memset(writer.page, 0xff, sizeof(writer.page));
        memcpy(writer.page, &h, sizeof(h));
        return program_page(writer.base, writer.page);
    }
    return true;
}
