#include <string.h>

#include "check.h"
#include "updater.h"

enum {
    IMAGE_SECTORS = 70,
    IMAGE_BYTES = IMAGE_SECTORS * UPDATE_SECTOR_BYTES + 4,
    COPY_AT = 40 * UPDATE_SECTOR_BYTES,
    STORAGE_SECTORS = UPDATE_SLOTS * UPDATE_SLOT_SECTORS,
    NEVER = -1
};

static uint8_t file[IMAGE_BYTES];
static uint8_t storage[STORAGE_SECTORS][UPDATE_SECTOR_BYTES];
static uint8_t before[STORAGE_SECTORS][UPDATE_SECTOR_BYTES];
static int writes;
static int fail_write_at;
static int corrupt_write_at;
static int writes_with_no_bootable_slot;
static uint32_t last_percent;

static void put_word(uint8_t *bytes, uint32_t value)
{
    for (int index = 0; index < 4; index++) {
        bytes[index] = (uint8_t)(value >> (8 * index));
    }
}

static void seal(uint8_t *image)
{
    uint32_t crc = 0;
    memcpy(image + COPY_AT, image, UPDATE_SECTOR_BYTES);
    for (int index = 0; index < IMAGE_BYTES - 4; index++) {
        crc ^= (uint32_t)image[index] << 24;
        for (int bit = 0; bit < 8; bit++) {
            crc = (crc & 0x80000000u) != 0 ? crc << 1 ^ 0x04C10DB7u : crc << 1;
        }
    }
    put_word(image + IMAGE_BYTES - 4, crc);
}

static void build(uint8_t *image, uint32_t version)
{
    for (int index = 0; index < IMAGE_BYTES; index++) {
        image[index] = (uint8_t)(index * 7 + index / 512 + (int)version);
    }
    put_word(image + 4, (version - 100) << 16 | 0x0100u);
    memcpy(image + 0x10, "Rockchip", 8);
    put_word(image + 0x1F4, COPY_AT);
    memcpy(image + 0x1F8, "RKnanoFW", 8);
    put_word(image + 0x200, 0x03050000u);
    put_word(image + 0x204, 82);
    seal(image);
}

static bool bootable(int slot)
{
    const uint8_t *header = storage[slot * UPDATE_SLOT_SECTORS];
    return memcmp(header + 0x1F8, "RKnanoFW", 8) == 0 &&
           memcmp(header, storage[slot * UPDATE_SLOT_SECTORS + COPY_AT / UPDATE_SECTOR_BYTES],
                  UPDATE_SECTOR_BYTES) == 0;
}

static bool holds_file(int slot)
{
    return memcmp(storage[slot * UPDATE_SLOT_SECTORS], file, IMAGE_BYTES - 4) == 0;
}

static bool read_file(uint32_t offset, void *buffer, uint32_t length)
{
    if (offset + length > IMAGE_BYTES) {
        return false;
    }
    memcpy(buffer, file + offset, length);
    return true;
}

static bool read_storage(uint32_t sector, uint32_t count, void *buffer)
{
    CHECK(sector + count <= STORAGE_SECTORS);
    memcpy(buffer, storage[sector], count * UPDATE_SECTOR_BYTES);
    return true;
}

static bool write_storage(uint32_t sector, const void *buffer)
{
    CHECK(sector % UPDATE_SLOT_SECTORS < IMAGE_SECTORS);
    if (writes++ == fail_write_at) {
        return false;
    }
    memcpy(storage[sector], buffer, UPDATE_SECTOR_BYTES);
    if (writes - 1 == corrupt_write_at) {
        storage[sector][33] ^= 1;
    }
    if (!bootable(0) && !bootable(1)) {
        writes_with_no_bootable_slot++;
    }
    return true;
}

static void progress(uint32_t percent)
{
    CHECK(percent > last_percent && percent <= 100);
    last_percent = percent;
}

static const UpdateDevice DEVICE = {read_file, read_storage, write_storage, progress};

static void start(void)
{
    build(file, 238);
    memset(storage, 0xA5, sizeof storage);
    for (int slot = 0; slot < UPDATE_SLOTS; slot++) {
        memcpy(storage[slot * UPDATE_SLOT_SECTORS], file, IMAGE_BYTES - 4);
    }
    memcpy(before, storage, sizeof storage);
    build(file, 239);
    writes = 0;
    fail_write_at = NEVER;
    corrupt_write_at = NEVER;
    writes_with_no_bootable_slot = 0;
    last_percent = 0;
}

static UpdateCheck check(uint32_t bytes)
{
    uint32_t version = 0;
    UpdateCheck result = updater_check(&DEVICE, bytes, &version);
    CHECK_EQ(writes, 0);
    return result;
}

static void an_update_fills_both_slots_and_nothing_else(void)
{
    start();
    uint32_t version = 0;
    CHECK_EQ(updater_check(&DEVICE, IMAGE_BYTES, &version), UPDATE_OK);
    CHECK_EQ(version, 239);
    CHECK(updater_install(&DEVICE, IMAGE_BYTES));
    CHECK(holds_file(0) && holds_file(1));
    CHECK_EQ(last_percent, 100);
    CHECK_EQ(writes_with_no_bootable_slot, 0);
    size_t rest = (UPDATE_SLOT_SECTORS - IMAGE_SECTORS) * UPDATE_SECTOR_BYTES;
    for (int slot = 0; slot < UPDATE_SLOTS; slot++) {
        int after = slot * UPDATE_SLOT_SECTORS + IMAGE_SECTORS;
        CHECK(memcmp(storage[after], before[after], rest) == 0);
    }
}

static void wrong_files_are_refused_without_a_write(void)
{
    start();
    CHECK_EQ(check(0), UPDATE_NOT_FIRMWARE);
    CHECK_EQ(check(3), UPDATE_NOT_FIRMWARE);
    CHECK_EQ(check(4), UPDATE_NOT_FIRMWARE);
    CHECK_EQ(check(IMAGE_BYTES - 1), UPDATE_NOT_FIRMWARE);
    CHECK_EQ(check((UPDATE_SLOT_SECTORS + 1) * UPDATE_SECTOR_BYTES + 4), UPDATE_NOT_FIRMWARE);
    file[0x1F8] = 'X';
    seal(file);
    CHECK_EQ(check(IMAGE_BYTES), UPDATE_NOT_FIRMWARE);
    build(file, 239);
    put_word(file + 0x204, 91);
    seal(file);
    CHECK_EQ(check(IMAGE_BYTES), UPDATE_NOT_FIRMWARE);
}

static void damaged_files_are_refused_without_a_write(void)
{
    start();
    file[IMAGE_BYTES / 2] ^= 1;
    CHECK_EQ(check(IMAGE_BYTES), UPDATE_DAMAGED);
    build(file, 239);
    CHECK_EQ(check(IMAGE_BYTES - UPDATE_SECTOR_BYTES), UPDATE_DAMAGED);
    put_word(file + 0x1F4, 0xFFFFFE00u);
    CHECK_EQ(check(IMAGE_BYTES), UPDATE_DAMAGED);
}

static void storage_without_a_firmware_slot_is_refused(void)
{
    start();
    memset(storage, 0, sizeof storage);
    CHECK_EQ(check(IMAGE_BYTES), UPDATE_NO_SLOTS);
}

static void stopping_at_any_write_leaves_a_bootable_slot_and_a_retry_works(void)
{
    start();
    CHECK(updater_install(&DEVICE, IMAGE_BYTES));
    int total = writes;
    for (int stop = 0; stop < total; stop++) {
        start();
        fail_write_at = stop;
        CHECK(!updater_install(&DEVICE, IMAGE_BYTES));
        CHECK(bootable(0) || bootable(1));
        fail_write_at = NEVER;
        last_percent = 0;
        writes = 0;
        CHECK_EQ(check(IMAGE_BYTES), UPDATE_OK);
        CHECK(updater_install(&DEVICE, IMAGE_BYTES));
        CHECK(holds_file(0) && holds_file(1));
        CHECK_EQ(writes_with_no_bootable_slot, 0);
    }
}

static void a_garbled_write_is_caught(void)
{
    start();
    corrupt_write_at = 20;
    CHECK(!updater_install(&DEVICE, IMAGE_BYTES));
    CHECK(bootable(0));
}

int main(void)
{
    an_update_fills_both_slots_and_nothing_else();
    wrong_files_are_refused_without_a_write();
    damaged_files_are_refused_without_a_write();
    storage_without_a_firmware_slot_is_refused();
    stopping_at_any_write_leaves_a_bootable_slot_and_a_retry_works();
    a_garbled_write_is_caught();
    return check_report();
}
