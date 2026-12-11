#include "run70.h"
#include <stdio.h>
#include <string.h>

enum {
    FAT_SECTORS = 9, ROOT_ENTRIES = 224, ROOT_LBA = 1 + 2 * FAT_SECTORS,
    DATA_LBA = ROOT_LBA + ROOT_ENTRIES * 32 / DISK_SECTOR_SIZE,
    INFO_CLUSTER = 2, INFO_SECTORS = 2, CSV_CLUSTER = INFO_CLUSTER + INFO_SECTORS
};
static const char csv_header[] = "time_ms,left_black,right_black,command,vsys_mv,event\r\n";
static const char row_template[] = "0000000.000,0,0,FWD,00000,RUN\r\n";
enum {
    ROW_BYTES = sizeof(row_template) - 1,
    MAX_CSV_CLUSTERS = (sizeof(csv_header) - 1 + MAX_RECORDS * ROW_BYTES +
                        DISK_SECTOR_SIZE - 1) / DISK_SECTOR_SIZE
};
typedef struct {
    RunLog log;
    size_t size;
    unsigned cluster;
} CsvFile;
/* Read-only FAT12 volume: INFO.TXT, RUN70.CSV (latest completed run) and
 * PARTIAL.CSV (a newer run cut short). */
static CsvFile csv[2];
static const char csv_names[2][12] = {"RUN70   CSV", "PARTIAL CSV"};
static uint8_t fat[FAT_SECTORS * DISK_SECTOR_SIZE];
static char info[INFO_SECTORS * DISK_SECTOR_SIZE];
static size_t info_size;
_Static_assert(CSV_CLUSTER + 2 * MAX_CSV_CLUSTERS <= DISK_SECTORS - DATA_LBA + INFO_CLUSTER,
               "both files must fit the volume");

static void le16(uint8_t *p, uint16_t n)
{
    p[0] = (uint8_t)n;
    p[1] = (uint8_t)(n >> 8);
}

static void le32(uint8_t *p, uint32_t n)
{
    le16(p, (uint16_t)n);
    le16(p + 2, (uint16_t)(n >> 16));
}

static void set_cluster(unsigned n, unsigned value)
{
    const unsigned off = n + n / 2;
    if (n & 1u) {
        fat[off] = (fat[off] & 0x0f) | (uint8_t)(value << 4);
        fat[off + 1] = (uint8_t)(value >> 4);
    } else {
        fat[off] = (uint8_t)value;
        fat[off + 1] = (fat[off + 1] & 0xf0) | (uint8_t)(value >> 8);
    }
}

static size_t csv_bytes(RunLog log)
{
    return log.count ? sizeof(csv_header) - 1 + log.count * ROW_BYTES : 0;
}

/* Returns the next free cluster. */
static unsigned chain(unsigned first, size_t size)
{
    const unsigned clusters = (size + DISK_SECTOR_SIZE - 1) / DISK_SECTOR_SIZE;
    for (unsigned i = 0; i < clusters; ++i)
        set_cluster(first + i, i + 1 == clusters ? 0xfff : first + i + 1);
    return first + clusters;
}

/* Time from the start to the first E-stop. */
static void stopwatch(char *out, size_t size, const char *file, RunLog run)
{
    if (!run.count) return;
    const bool button = run.samples[0].track & TRACK_START_FLAG;
    const char *start = button ? "GP0 button press" : "power-on";
    for (uint32_t i = 0; i < run.count; ++i) {
        if (run.samples[i].drive != BUTTON_STOP_COMMAND) continue;
        const uint32_t ms = run.samples[i].elapsed_us / 1000u;
        snprintf(out, size, "%s stopwatch: %lu.%03lu s from %s to the first EST.\r\n", file,
                 (unsigned long)(ms / 1000u), (unsigned long)(ms % 1000u), start);
        return;
    }
    snprintf(out, size, "%s: started by %s, no EST.\r\n", file, start);
}

void disk_init(RunLog log, RunLog unfinished)
{
    memset(fat, 0, sizeof(fat));
    set_cluster(0, 0xff0);
    set_cluster(1, 0xfff);
    csv[0] = (CsvFile){log, csv_bytes(log), CSV_CLUSTER};
    csv[1] = (CsvFile){unfinished, csv_bytes(unfinished), chain(CSV_CLUSTER, csv[0].size)};
    chain(csv[1].cluster, csv[1].size);

    char cut[96] = "";
    if (unfinished.count) {
        const uint32_t us = unfinished.samples[unfinished.count - 1].elapsed_us;
        snprintf(cut, sizeof(cut),
            "Newer unfinished run: %lu.%02lu s (power cut before 70 s).\r\n"
            "File: PARTIAL.CSV\r\n",
            (unsigned long)(us / 1000000u), (unsigned long)(us / 10000u % 100u));
    }
    char watch[2][96] = {"", ""};
    stopwatch(watch[0], sizeof(watch[0]), "RUN70.CSV", log);
    stopwatch(watch[1], sizeof(watch[1]), "PARTIAL.CSV", unfinished);
    const int length = snprintf(info, sizeof(info),
        "PICOLOG - LineTracer 70 s\r\nCompleted run: %lu\r\nRows: %lu\r\n%s%s%s%s"
        "Battery on VSYS starts a new run. USB opens this read-only disk.\r\n"
        "Button start: press GP0 during the three boot flashes. The car waits\r\n"
        "(LED 2 Hz) until the next press, which starts the run and the clock.\r\n"
        "A later press is the E-stop (EST); press again to drive on.\r\n"
        "Time 0 is the first control tick after the boot flashes, or the start press.\r\n"
        "Black=1, white=0.\r\n"
        "FWD=forward, RGT=right, LFT=left, STP=stop, EST=GP0 button stop, BRK=brake,\r\n"
        "STR=straighten after a short correction. MEM=U-turn rule kept left.\r\n"
        "BTN=first row of a run started by the GP0 button.\r\n"
        "vsys_mv is the battery voltage (VSYS) in mV. END marks the end of logging.\r\n",
        (unsigned long)log.generation, (unsigned long)log.count,
        log.count ? "File: RUN70.CSV\r\n" : "No completed run recorded.\r\n", watch[0], cut, watch[1]);
    info_size = length < 0 ? 0u : (size_t)length < sizeof(info) ? (size_t)length : sizeof(info) - 1u;
    chain(INFO_CLUSTER, info_size ? info_size : 1u);
}

static void boot_sector(uint8_t *p)
{
    p[0] = 0xeb; p[1] = 0x3c; p[2] = 0x90;
    memcpy(p + 3, "MSDOS5.0", 8);
    le16(p + 11, DISK_SECTOR_SIZE);
    p[13] = 1;
    le16(p + 14, 1);
    p[16] = 2;
    le16(p + 17, ROOT_ENTRIES);
    le16(p + 19, DISK_SECTORS);
    p[21] = 0xf0;
    le16(p + 22, FAT_SECTORS);
    le16(p + 24, 18);
    le16(p + 26, 2);
    p[38] = 0x29;
    /* The serial changes with the content so a host does not reuse a cached view. */
    le32(p + 39, 0x70747901u + csv[0].log.generation + csv[1].log.count * 0x10000u);
    memcpy(p + 43, "PICOLOG    FAT12   ", 19);
    p[510] = 0x55; p[511] = 0xaa;
}

static void dir_entry(uint8_t *p, const char name[11], unsigned attr,
                      unsigned cluster, uint32_t size)
{
    memcpy(p, name, 11);
    p[11] = attr;
    le16(p + 16, 0x21);  /* 1980-01-01 */
    le16(p + 18, 0x21);
    le16(p + 24, 0x21);
    le16(p + 26, cluster);
    le32(p + 28, size);
}

static void decimal(char *end, unsigned digits, uint32_t value)
{
    while (digits--) {
        *--end = (char)('0' + value % 10u);
        value /= 10u;
    }
}

static void format_row(const RunLog *log, uint32_t index, char row[ROW_BYTES])
{
    static const char commands[][4] = {"FWD", "RGT", "LFT", "STP", "EST", "BRK", "STR"};
    const RunSample *s = &log->samples[index];
    memcpy(row, row_template, ROW_BYTES);
    decimal(row + 7, 7, s->elapsed_us / 1000u);
    decimal(row + 11, 3, s->elapsed_us % 1000u);
    row[12] += (s->track >> 1) & 1u;
    row[14] += s->track & 1u;
    memcpy(row + 16, s->drive < sizeof(commands) / sizeof(commands[0]) ? commands[s->drive] : "???", 3);
    decimal(row + 25, 5, s->duty);
    if (index + 1 == log->count)
        memcpy(row + 26, "END", 3);
    else if (s->track & TRACK_MEM_FLAG)
        memcpy(row + 26, "MEM", 3);
    else if (s->track & TRACK_START_FLAG)
        memcpy(row + 26, "BTN", 3);
}

static void read_csv(const CsvFile *file, uint32_t pos, uint8_t *p, size_t len)
{
    const size_t header_size = sizeof(csv_header) - 1;
    while (len && pos < file->size) {
        const char *text;
        char row[ROW_BYTES];
        size_t size;
        if (pos < header_size) {
            text = csv_header + pos;
            size = header_size - pos;
        } else {
            uint32_t data_pos = pos - header_size;
            format_row(&file->log, data_pos / ROW_BYTES, row);
            unsigned within = data_pos % ROW_BYTES;
            text = row + within;
            size = ROW_BYTES - within;
        }
        if (size > len) size = len;
        memcpy(p, text, size);
        len -= size; pos += size; p += size;
    }
}

static void sector_read(uint32_t lba, uint8_t *p)
{
    memset(p, 0, DISK_SECTOR_SIZE);
    if (lba == 0) {
        boot_sector(p);
    } else if (lba < ROOT_LBA) {
        memcpy(p, fat + ((lba - 1) % FAT_SECTORS) * DISK_SECTOR_SIZE, DISK_SECTOR_SIZE);
    } else if (lba == ROOT_LBA) {
        dir_entry(p, "PICOLOG    ", 0x08, 0, 0);
        dir_entry(p + 32, "INFO    TXT", 0x21, INFO_CLUSTER, info_size);
        uint8_t *entry = p + 64;
        for (unsigned i = 0; i < 2; ++i) {
            if (csv[i].size) {
                dir_entry(entry, csv_names[i], 0x21, csv[i].cluster, csv[i].size);
                entry += 32;
            }
        }
    } else if (lba >= DATA_LBA && lba < DATA_LBA + INFO_SECTORS) {
        const size_t pos = (lba - DATA_LBA) * DISK_SECTOR_SIZE;
        if (pos < info_size)
            memcpy(p, info + pos, info_size - pos < DISK_SECTOR_SIZE ? info_size - pos : DISK_SECTOR_SIZE);
    } else if (lba >= DATA_LBA + INFO_SECTORS) {
        const unsigned cluster = lba - DATA_LBA + INFO_CLUSTER;
        for (unsigned i = 0; i < 2; ++i) {
            if (cluster < csv[i].cluster) continue;
            const uint32_t pos = (cluster - csv[i].cluster) * DISK_SECTOR_SIZE;
            if (pos < csv[i].size) read_csv(&csv[i], pos, p, DISK_SECTOR_SIZE);
        }
    }
}

bool disk_read(uint32_t lba, uint32_t offset, void *out, uint32_t size)
{
    if (lba >= DISK_SECTORS || offset >= DISK_SECTOR_SIZE ||
        size > (DISK_SECTORS - lba) * DISK_SECTOR_SIZE - offset)
        return false;
    uint8_t *dest = out;
    uint8_t partial[DISK_SECTOR_SIZE];
    while (size) {
        uint32_t take = DISK_SECTOR_SIZE - offset;
        if (take > size) take = size;
        if (take == DISK_SECTOR_SIZE) {
            sector_read(lba, dest);
        } else {
            sector_read(lba, partial);
            memcpy(dest, partial + offset, take);
        }
        dest += take; size -= take; ++lba; offset = 0;
    }
    return true;
}
