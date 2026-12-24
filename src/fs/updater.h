#pragma once

#include <stdbool.h>
#include <stdint.h>

enum {
    UPDATE_SECTOR_BYTES = 512,
    UPDATE_SLOT_SECTORS = 0x7800,
    UPDATE_SLOTS = 2
};

typedef struct UpdateDevice {
    bool (*read_file)(uint32_t offset, void *buffer, uint32_t length);
    /* Sector 0 is the first sector of slot 1; slot 2 follows at UPDATE_SLOT_SECTORS. */
    bool (*read)(uint32_t sector, uint32_t count, void *buffer);
    bool (*write)(uint32_t sector, const void *buffer);
    void (*progress)(uint32_t percent);
} UpdateDevice;

typedef enum UpdateCheck {
    UPDATE_OK,
    UPDATE_NOT_FIRMWARE,
    UPDATE_DAMAGED,
    UPDATE_NO_SLOTS
} UpdateCheck;

/* Only reads. version is 0 for images without a kanofw-style version, such as Fosi's. */
UpdateCheck updater_check(const UpdateDevice *device, uint32_t file_bytes, uint32_t *version);
bool updater_install(const UpdateDevice *device, uint32_t file_bytes);
