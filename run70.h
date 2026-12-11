#pragma once
#include <stdint.h>
#include <stdbool.h>

enum {
    CONTROL_INTERVAL_US = 2000,
    LOG_INTERVAL_MS = 10,
    LOG_EVERY_TICKS = LOG_INTERVAL_MS * 1000 / CONTROL_INTERVAL_US,
    RUN_US = 70000000u,
    MAX_RECORDS = RUN_US / (LOG_INTERVAL_MS * 1000u) + 1u,
    STOP_PIN = 0,

    FORWARD_COMMAND = 0,
    TURN_RIGHT_COMMAND = 1,
    TURN_LEFT_COMMAND = 2,
    STOP_COMMAND = 3,
    BUTTON_STOP_COMMAND = 4,
    BRAKE_COMMAND = 5,
    STRAIGHTEN_COMMAND = 6,

    TRACK_MEM_FLAG = 4,    /* left pivot kept by the U-turn rule */
    TRACK_START_FLAG = 8,  /* first row of a run started by the button */
};

typedef struct {
    uint32_t elapsed_us;
    uint16_t duty;   /* VSYS in mV */
    uint8_t track;   /* bit 1 left sensor, bit 0 right sensor, plus flags */
    uint8_t drive;   /* command */
} RunSample;
_Static_assert(sizeof(RunSample) == 8, "flash record size");

typedef struct {
    const RunSample *samples;
    uint32_t count;
    uint32_t generation;
} RunLog;

void drive_init(void);
RunSample drive_tick(uint32_t elapsed_us);
RunSample drive_stop(uint32_t elapsed_us);

void stop_button_init(void);
void run_until_usb(void);

RunLog log_latest(void);
RunLog log_unfinished(void);
bool log_begin(void);
bool log_append(RunSample sample);

enum { DISK_SECTOR_SIZE = 512, DISK_SECTORS = 2880 };
void disk_init(RunLog log, RunLog unfinished);
bool disk_read(uint32_t lba, uint32_t offset, void *out, uint32_t size);
