#pragma once

#include <stdint.h>

#define CORE1_AREA_BYTES 0x100u
#define CORE1_READY_MAGIC 0x4B414E31u

#define CORE1_DECODER_BASE 0x01059400u
#define CORE1_DECODER_BYTES 0x6B00u
#define CORE1_CONTROL_BASE 0x0105FF00u
#define CORE1_DECODER_MAGIC 0x31464B4Bu
#define CORE1_PROTOCOL 3u
#define CORE1_SOFTWARE_MAX_RATE 48000u
#define CORE1_VECTOR_MAGIC 7u
#define CORE1_VECTOR_PROTOCOL 8u
#define CORE1_FRAMES_KEY 0x46724D34u

enum {
    CORE1_OPEN = 1,
    CORE1_SEEK = 2,
    CORE1_BLOCK = 3
};

/* Whether the FLAC predictor passed its test. Core 1 fills it in, and it outlives core 1 restarts.
   Decoders older than V253 leave it at 0. */
enum {
    CORE1_LPC_UNTESTED = 0,
    CORE1_LPC_WORKS = 1,
    CORE1_LPC_FAILED = 2
};

typedef struct Core1Control {
    uint32_t ready;
    uint32_t command;
    uint32_t argument;
    uint32_t left;
    uint32_t right;
    uint32_t capacity;
    uint32_t posted;
    uint32_t finished;
    int32_t result;
    uint32_t sample_rate;
    uint32_t total_low;
    uint32_t total_high;
    uint32_t audio_offset;
    uint32_t channels;
    uint32_t bits;
    uint32_t read_offset;
    uint32_t read_length;
    uint32_t read_buffer;
    uint32_t read_posted;
    uint32_t read_finished;
    uint32_t read_ok;
    uint32_t lpc;
    /* From V255. FLAC inside another file: frames_key is CORE1_FRAMES_KEY, the stream info is at
       info_offset, the frames run from frames_offset to the size given with CORE1_OPEN. */
    uint32_t frames_key;
    uint32_t info_offset;
    uint32_t frames_offset;
    uint32_t max_block;
} Core1Control;
