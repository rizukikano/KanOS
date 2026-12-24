#include "updater.h"

#include <string.h>

#define CRC_POLYNOMIAL 0x04C10DB7u
#define LOAD_BASE 0x03050000u

enum {
    CHUNK_SECTORS = 8,
    CHUNK_BYTES = CHUNK_SECTORS * UPDATE_SECTOR_BYTES,
    CRC_BYTES = 4,
    VERSION_OFFSET = 0x4,
    VERSION_BASE = 100,
    BRAND_OFFSET = 0x10,
    COPY_OFFSET = 0x1F4,
    MAGIC_OFFSET = 0x1F8,
    TABLE_OFFSET = 0x200,
    TABLE_ROWS = 82,
    TAG_BYTES = 8,
    HEAD_BYTES = 2 * UPDATE_SECTOR_BYTES
};

static _Alignas(4) uint8_t chunk[CHUNK_BYTES];
static _Alignas(4) uint8_t other[CHUNK_BYTES];

static uint32_t word_at(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 | (uint32_t)bytes[2] << 16 |
           (uint32_t)bytes[3] << 24;
}

static bool has_magic(const uint8_t *header)
{
    return memcmp(header + MAGIC_OFFSET, "RKnanoFW", TAG_BYTES) == 0;
}

/* The row count tells DAP Neo images from those of other players with the same chip. */
static bool for_this_player(const uint8_t *head)
{
    return has_magic(head) && memcmp(head + BRAND_OFFSET, "Rockchip", TAG_BYTES) == 0 &&
           word_at(head + TABLE_OFFSET) == LOAD_BASE &&
           word_at(head + TABLE_OFFSET + 4) == TABLE_ROWS;
}

static bool copy_offset_fits(uint32_t offset, uint32_t bytes)
{
    return offset != 0 && offset % UPDATE_SECTOR_BYTES == 0 &&
           offset <= bytes - UPDATE_SECTOR_BYTES;
}

static bool slot_boots(const UpdateDevice *device, uint32_t slot)
{
    uint32_t base = slot * UPDATE_SLOT_SECTORS;
    if (!device->read(base, 1, chunk) || !has_magic(chunk)) {
        return false;
    }
    uint32_t copy = word_at(chunk + COPY_OFFSET);
    return copy_offset_fits(copy, UPDATE_SLOT_SECTORS * UPDATE_SECTOR_BYTES) &&
           device->read(base + copy / UPDATE_SECTOR_BYTES, 1, other) &&
           memcmp(chunk, other, UPDATE_SECTOR_BYTES) == 0;
}

static bool crc_matches(const UpdateDevice *device, uint32_t payload)
{
    uint32_t crc = 0;
    for (uint32_t offset = 0; offset < payload; offset += CHUNK_BYTES) {
        uint32_t length = payload - offset < CHUNK_BYTES ? payload - offset : CHUNK_BYTES;
        if (!device->read_file(offset, chunk, length)) {
            return false;
        }
        for (uint32_t index = 0; index < length; index++) {
            crc ^= (uint32_t)chunk[index] << 24;
            for (int bit = 0; bit < 8; bit++) {
                crc = crc << 1 ^ ((crc >> 31) != 0 ? CRC_POLYNOMIAL : 0);
            }
        }
    }
    return device->read_file(payload, other, CRC_BYTES) && word_at(other) == crc;
}

UpdateCheck updater_check(const UpdateDevice *device, uint32_t file_bytes, uint32_t *version)
{
    uint32_t payload = file_bytes - CRC_BYTES;
    if (file_bytes % UPDATE_SECTOR_BYTES != CRC_BYTES || payload < HEAD_BYTES ||
        payload > UPDATE_SLOT_SECTORS * UPDATE_SECTOR_BYTES ||
        !device->read_file(0, chunk, HEAD_BYTES) || !for_this_player(chunk)) {
        return UPDATE_NOT_FIRMWARE;
    }
    uint32_t stamp = word_at(chunk + VERSION_OFFSET);
    *version = (stamp & 0xFFFFu) == 0x0100u ? (stamp >> 16) + VERSION_BASE : 0;
    uint32_t copy = word_at(chunk + COPY_OFFSET);
    if (!copy_offset_fits(copy, payload) ||
        !device->read_file(copy, other, UPDATE_SECTOR_BYTES) ||
        memcmp(chunk, other, UPDATE_SECTOR_BYTES) != 0 || !crc_matches(device, payload)) {
        return UPDATE_DAMAGED;
    }
    return slot_boots(device, 0) || slot_boots(device, 1) ? UPDATE_OK : UPDATE_NO_SLOTS;
}

static bool copy_sectors(const UpdateDevice *device, uint32_t base, uint32_t from, uint32_t to)
{
    for (uint32_t sector = from; sector < to; sector += CHUNK_SECTORS) {
        uint32_t count = to - sector < CHUNK_SECTORS ? to - sector : CHUNK_SECTORS;
        uint32_t length = count * UPDATE_SECTOR_BYTES;
        if (!device->read_file(sector * UPDATE_SECTOR_BYTES, chunk, length)) {
            return false;
        }
        for (uint32_t index = 0; index < count; index++) {
            if (!device->write(base + sector + index, chunk + index * UPDATE_SECTOR_BYTES)) {
                return false;
            }
        }
        if (!device->read(base + sector, count, other) || memcmp(chunk, other, length) != 0) {
            return false;
        }
    }
    return true;
}

/* The header goes last, so a slot cut short is never taken for a complete one. */
static bool write_slot(const UpdateDevice *device, uint32_t slot, uint32_t sectors, uint32_t percent)
{
    enum { STEPS = 50 };
    uint32_t base = slot * UPDATE_SLOT_SECTORS;
    memset(chunk, 0xFF, UPDATE_SECTOR_BYTES);
    if (!device->write(base, chunk)) {
        return false;
    }
    uint32_t from = 1;
    for (uint32_t step = 1; step <= STEPS; step++) {
        uint32_t to = 1 + (sectors - 1) * step / STEPS;
        if (!copy_sectors(device, base, from, to)) {
            return false;
        }
        from = to;
        device->progress(percent + step);
    }
    return copy_sectors(device, base, 0, 1);
}

bool updater_install(const UpdateDevice *device, uint32_t file_bytes)
{
    uint32_t sectors = file_bytes / UPDATE_SECTOR_BYTES;
    /* Start with a slot that is already broken, so a working one is there until the other is. */
    uint32_t first = slot_boots(device, 0) ? 1 : 0;
    return write_slot(device, first, sectors, 0) && write_slot(device, 1 - first, sectors, 50);
}
