#pragma once

#include <stdbool.h>
#include <stdint.h>

enum {
    MSC_SECTOR_BYTES = 512,
    /* The most sectors one disk read or write carries. */
    MSC_BUFFER_SECTORS = 64,
    MSC_BUFFER_BYTES = MSC_BUFFER_SECTORS * MSC_SECTOR_BYTES
};

typedef struct MscDisk {
    bool (*read)(void *context, uint32_t lba, uint32_t count, void *buffer);
    bool (*write)(void *context, uint32_t lba, uint32_t count, const void *buffer);
    uint32_t sectors;
    void *context;
} MscDisk;

typedef struct Msc {
    MscDisk disk;
    uint8_t *buffer;
    uint32_t tag;
    uint32_t host_left;
    uint32_t residue;
    uint32_t data_left;
    uint32_t lba;
    uint32_t position;
    uint32_t filled;
    uint32_t commands;
    uint8_t state;
    uint8_t status;
    uint8_t sense_key;
    uint8_t sense_code;
    bool host_in;
    bool stall_pending;
    bool ejected;
} Msc;

/* buffer holds MSC_BUFFER_BYTES. */
void msc_init(Msc *msc, MscDisk disk, uint8_t *buffer);
void msc_reset(Msc *msc);
void msc_receive(Msc *msc, const uint8_t *packet, uint32_t length);
bool msc_next_in(Msc *msc, uint8_t *out, uint32_t capacity, uint32_t *length);
bool msc_take_stall_in(Msc *msc);
void msc_halt_cleared(Msc *msc, uint8_t endpoint);
bool msc_ejected(const Msc *msc);
/* Commands the host has sent since the last reset. */
uint32_t msc_commands(const Msc *msc);
