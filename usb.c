#include "run70.h"
#include "tusb.h"
#include "pico/unique_id.h"
#include <string.h>

static const tusb_desc_device_t device = {
    .bLength = sizeof(tusb_desc_device_t), .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0200, .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = 0xcafe, .idProduct = 0x4002, .bcdDevice = 0x0100,
    .iManufacturer = 1, .iProduct = 2, .iSerialNumber = 3, .bNumConfigurations = 1
};
static const uint8_t config[] = {
    TUD_CONFIG_DESCRIPTOR(1, 1, 0, TUD_CONFIG_DESC_LEN + TUD_MSC_DESC_LEN, 0, 100),
    TUD_MSC_DESCRIPTOR(0, 0, 0x01, 0x81, 64)
};

uint8_t const *tud_descriptor_device_cb(void) { return (const uint8_t *)&device; }
uint8_t const *tud_descriptor_configuration_cb(uint8_t index)
{
    return index == 0 ? config : NULL;
}

uint16_t const *tud_descriptor_string_cb(uint8_t index, uint16_t langid)
{
    (void)langid;
    static uint16_t desc[32];
    char serial[2 * PICO_UNIQUE_BOARD_ID_SIZE_BYTES + 1];
    const char *s;
    if (index == 0) {
        desc[0] = (TUSB_DESC_STRING << 8) | 4;
        desc[1] = 0x0409;
        return desc;
    } else if (index == 1) s = "LineTracer";
    else if (index == 2) s = "Pico Run Log";
    else if (index == 3) {
        pico_get_unique_board_id_string(serial, sizeof(serial));
        s = serial;
    } else return NULL;
    size_t n = strlen(s);
    if (n > 31) n = 31;
    for (size_t i = 0; i < n; ++i) desc[1+i] = (uint8_t)s[i];
    desc[0] = (TUSB_DESC_STRING << 8) | (2u + 2u * n);
    return desc;
}

void tud_msc_inquiry_cb(uint8_t lun, uint8_t vendor[8], uint8_t product[16], uint8_t rev[4])
{
    (void)lun;
    memcpy(vendor, "Pico    ", 8);
    memcpy(product, "LineTracer Log  ", 16);
    memcpy(rev, "1.00", 4);
}

static bool ejected;
void tud_mount_cb(void) { ejected = false; }

bool tud_msc_test_unit_ready_cb(uint8_t lun)
{
    if (ejected) tud_msc_set_sense(lun, SCSI_SENSE_NOT_READY, 0x3a, 0);
    return !ejected;
}

void tud_msc_capacity_cb(uint8_t lun, uint32_t *blocks, uint16_t *size)
{
    (void)lun;
    *blocks = DISK_SECTORS;
    *size = DISK_SECTOR_SIZE;
}

bool tud_msc_is_writable_cb(uint8_t lun) { (void)lun; return false; }

bool tud_msc_start_stop_cb(uint8_t lun, uint8_t condition, bool start, bool load_eject)
{
    (void)lun; (void)condition;
    if (load_eject) ejected = !start;
    return true;
}

int32_t tud_msc_read10_cb(uint8_t lun, uint32_t lba, uint32_t offset,
                         void *buffer, uint32_t size)
{
    if (ejected || !disk_read(lba, offset, buffer, size)) {
        tud_msc_set_sense(lun, ejected ? SCSI_SENSE_NOT_READY : SCSI_SENSE_ILLEGAL_REQUEST,
                          ejected ? 0x3a : 0x21, 0);
        return -1;
    }
    return (int32_t)size;
}

int32_t tud_msc_write10_cb(uint8_t lun, uint32_t lba, uint32_t offset,
                          uint8_t *buffer, uint32_t size)
{
    (void)lba; (void)offset; (void)buffer; (void)size;
    tud_msc_set_sense(lun, SCSI_SENSE_DATA_PROTECT, 0x27, 0);
    return -1;
}

int32_t tud_msc_scsi_cb(uint8_t lun, uint8_t const cmd[16], void *buffer, uint16_t size)
{
    (void)buffer; (void)size;
    if (cmd[0] == 0x35) return 0; /* SYNCHRONIZE CACHE (read-only). */
    tud_msc_set_sense(lun, SCSI_SENSE_ILLEGAL_REQUEST, 0x20, 0);
    return -1;
}
