#pragma once

#include <stdbool.h>
#include <stdint.h>

/* The chip's own FLAC predictor, next to core 1. Registers and job sequence follow NeoPod's
   flac_accel.c (GPL-3.0, github.com/danielNZ27/NeoPod-Fosi-DAP-Neo-Custom-Firmware). */

enum {
    LPC_ENGINE_TEST_SAMPLES = 4096
};

void lpc_engine_start(void);
/* Starts the engine and restores known blocks. The engine stays off unless every sample matches. */
bool lpc_engine_test(int32_t scratch[LPC_ENGINE_TEST_SAMPLES]);
bool lpc_engine_on(void);
bool lpc_engine_takes(int count, int order);
/* False means the engine stopped answering and the samples are damaged. */
bool lpc_engine_restore(int32_t *samples, int count, const int32_t *weights, int order, int shift);
