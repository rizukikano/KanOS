#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "sd_protocol.h"

typedef struct SdStatus {
    bool present;
    SdFailure failure;
    SdCard card;
} SdStatus;

SdStatus sdmmc_start(void);
bool sdmmc_read(void *context, uint32_t lba, uint32_t count, void *buffer);
bool sdmmc_write(void *context, uint32_t lba, const void *buffer);
bool sdmmc_write_sectors(void *context, uint32_t lba, uint32_t count, const void *buffer);

/* The firmware area of the internal storage; sector 0 is the start of slot 1. */
bool internal_start(void);
bool internal_read(uint32_t sector, uint32_t count, void *buffer);
bool internal_write(uint32_t sector, const void *buffer);
