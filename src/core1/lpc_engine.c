#include "lpc_engine.h"

#define REG(address) (*(volatile uint32_t *)(uintptr_t)(address))

#define CRU_ENGINE_GATE 0x4018008Cu
#define CRU_DMA_GATE 0x40180090u
#define CRU_DMA_RESET 0x401800C8u
#define CRU_ENGINE_RESET 0x401800CCu

#define ENGINE_BASE 0x01060000u
#define ENGINE_CONFIG (ENGINE_BASE + 0x00u)
#define ENGINE_CONTROL (ENGINE_BASE + 0x04u)
#define ENGINE_STATUS (ENGINE_BASE + 0x08u)
#define ENGINE_JOB (ENGINE_BASE + 0x0Cu)
#define ENGINE_MODE (ENGINE_BASE + 0x10u)
#define ENGINE_LPC (ENGINE_BASE + 0x2Cu)
#define ENGINE_INPUT (ENGINE_BASE + 0x40u)
#define ENGINE_OUTPUT (ENGINE_BASE + 0xA0u)
#define ENGINE_WEIGHTS 0x0106B000u
#define CONTROL_RUN 0x00008000u
#define STATUS_DONE 0x00008000u
#define JOB_FLAC 0xA0000000u
#define JOB_START 3u

#define DMA_BASE 0x01070000u
#define DMA_OUTPUT (DMA_BASE + 0x58u * 0u)
#define DMA_INPUT (DMA_BASE + 0x58u * 1u)
#define DMA_SOURCE 0x00u
#define DMA_DESTINATION 0x08u
#define DMA_NEXT 0x10u
#define DMA_CONTROL_LOW 0x18u
#define DMA_CONTROL_HIGH 0x1Cu
#define DMA_CONFIG_LOW 0x40u
#define DMA_CONFIG_HIGH 0x44u
#define DMA_RAW_TRANSFER (DMA_BASE + 0x2C0u)
#define DMA_CLEAR_FIRST (DMA_BASE + 0x338u)
#define DMA_CLEAR_LAST (DMA_BASE + 0x358u)
#define DMA_CLEAR_STEP 8u
#define DMA_CONFIG (DMA_BASE + 0x398u)
#define DMA_ENABLE (DMA_BASE + 0x3A0u)

enum {
    MAX_JOB = 4088,
    MAX_ORDER = 32,
    SMALLEST_ORDER = 3,
    SMALLEST_BLOCK = 192,
    JOB_LENGTH_SHIFT = 15,
    ORDER_SHIFT = 16,
    SHIFT_SHIFT = 8,
    SETTLE_READS = 4000,
    POLL_LIMIT = 400000
};

typedef struct TestBlock {
    uint16_t samples;
    uint8_t bits;
    uint8_t precision;
    uint8_t order;
    uint8_t shift;
} TestBlock;

/* 25 bits is the side channel of a 24-bit song; more than 4088 samples needs two jobs. */
static const TestBlock TEST_BLOCKS[] = {
    {4096, 25, 15, 32, 11}, {4093, 24, 15, 31, 14}, {4096, 24, 15, 12, 14},
    {1001, 16, 12, 8, 11},  {192, 24, 15, 3, 13},
};

static bool on;

static void barrier(void)
{
#ifdef __arm__
    __asm__ volatile("dsb" ::: "memory");
#endif
}

void lpc_engine_start(void)
{
    REG(CRU_ENGINE_GATE) = 0x02000000u;
    REG(CRU_DMA_GATE) = 0x08000000u;
    REG(CRU_ENGINE_RESET) = 0x00800080u;
    REG(CRU_DMA_RESET) = 0x00080008u;
    for (int read = 0; read < SETTLE_READS; read++) {
        (void)REG(ENGINE_STATUS);
    }
    REG(CRU_ENGINE_RESET) = 0x00800000u;
    REG(CRU_DMA_RESET) = 0x00080000u;
    REG(ENGINE_JOB) = JOB_FLAC;
    REG(ENGINE_MODE) = 3;
    REG(ENGINE_CONFIG) = 0x01080108u;
    REG(ENGINE_CONTROL) = 0x00830083u;
    on = true;
}

static void clear_dma_flags(void)
{
    for (uint32_t flags = DMA_CLEAR_FIRST; flags <= DMA_CLEAR_LAST; flags += DMA_CLEAR_STEP) {
        REG(flags) = 3;
    }
}

static void set_channel(uint32_t channel, uint32_t source, uint32_t destination,
                        uint32_t control, uint32_t length, uint32_t config_low,
                        uint32_t config_high)
{
    REG(channel + DMA_SOURCE) = source;
    REG(channel + DMA_DESTINATION) = destination;
    REG(channel + DMA_NEXT) = 0;
    REG(channel + DMA_CONTROL_LOW) = control;
    REG(channel + DMA_CONTROL_HIGH) = length;
    REG(channel + DMA_CONFIG_LOW) = config_low;
    REG(channel + DMA_CONFIG_HIGH) = config_high;
}

static bool wait_for(uint32_t address, uint32_t bit)
{
    for (int poll = 0; poll < POLL_LIMIT; poll++) {
        if ((REG(address) & bit) != 0) {
            return true;
        }
    }
    return false;
}

static bool run_job(int32_t *samples, uint32_t length, const int32_t *weights, int order, int shift)
{
    uint32_t address = (uint32_t)(uintptr_t)samples;
    uint32_t job = JOB_FLAC + (length << JOB_LENGTH_SHIFT);
    REG(ENGINE_JOB) = job;
    REG(ENGINE_CONTROL) = REG(ENGINE_CONTROL) | CONTROL_RUN;
    REG(ENGINE_LPC) = (uint32_t)order << ORDER_SHIFT | (uint32_t)shift << SHIFT_SHIFT;
    for (int index = 0; index < order; index++) {
        REG(ENGINE_WEIGHTS + 4u * (uint32_t)index) = (uint32_t)weights[order - 1 - index];
    }
    REG(ENGINE_JOB) = job + JOB_START;
    barrier();
    clear_dma_flags();
    set_channel(DMA_INPUT, address, ENGINE_INPUT, 0x02109125u, length, 0x800u, 0x807u);
    set_channel(DMA_OUTPUT, ENGINE_OUTPUT, address, 0x00A09425u, length, 0x400u, 0x7u);
    REG(DMA_CONFIG) = 1;
    REG(DMA_ENABLE) = 0x202u;
    REG(DMA_ENABLE) = 0x101u;
    bool done = wait_for(DMA_RAW_TRANSFER, 1) && wait_for(ENGINE_STATUS, STATUS_DONE);
    REG(ENGINE_CONTROL) = REG(ENGINE_CONTROL) & ~CONTROL_RUN;
    REG(DMA_CLEAR_FIRST) = 3;
    if (!done) {
        REG(DMA_ENABLE) = 0x300u;
    }
    barrier();
    return done;
}

bool lpc_engine_on(void)
{
    return on;
}

bool lpc_engine_takes(int count, int order)
{
    return on && order >= SMALLEST_ORDER && count >= SMALLEST_BLOCK;
}

bool lpc_engine_restore(int32_t *samples, int count, const int32_t *weights, int order, int shift)
{
    int restored = 0;
    while (on && restored < count) {
        int first = restored == 0 ? 0 : restored - order;
        int length = count - first < MAX_JOB ? count - first : MAX_JOB;
        on = run_job(samples + first, (uint32_t)length, weights, order, shift);
        restored = first + length;
    }
    return on;
}

static int32_t next_random(uint32_t *state, int bits)
{
    *state ^= *state << 13;
    *state ^= *state >> 17;
    *state ^= *state << 5;
    return (int32_t)*state >> (32 - bits);
}

static bool restores(const TestBlock *block, int32_t *samples)
{
    int32_t weights[MAX_ORDER];
    uint32_t state = 0x9E3779B9u;
    for (int tap = 0; tap < block->order; tap++) {
        weights[tap] = next_random(&state, block->precision);
    }
    uint32_t first = state;
    for (int index = 0; index < block->samples; index++) {
        samples[index] = next_random(&state, block->bits);
    }
    for (int index = block->samples - 1; index >= block->order; index--) {
        int64_t sum = 0;
        for (int tap = 0; tap < block->order; tap++) {
            sum += (int64_t)weights[tap] * samples[index - 1 - tap];
        }
        samples[index] = (int32_t)((uint32_t)samples[index] - (uint32_t)(sum >> block->shift));
    }
    if (!lpc_engine_restore(samples, block->samples, weights, block->order, block->shift)) {
        return false;
    }
    state = first;
    for (int index = 0; index < block->samples; index++) {
        if (samples[index] != next_random(&state, block->bits)) {
            return false;
        }
    }
    return true;
}

bool lpc_engine_test(int32_t scratch[LPC_ENGINE_TEST_SAMPLES])
{
    lpc_engine_start();
    for (uint32_t index = 0; on && index < sizeof TEST_BLOCKS / sizeof TEST_BLOCKS[0]; index++) {
        on = restores(&TEST_BLOCKS[index], scratch);
    }
    return on;
}
