#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "gfx.h"

enum {
    /* The rows that change with the volume; everything else stays as drawn. */
    USB_PANEL_VOLUME_TOP = 212,
    USB_PANEL_VOLUME_BOTTOM = 244
};

typedef enum UsbStage {
    USB_STAGE_STARTING,
    USB_STAGE_WAITING,
    USB_STAGE_ACTIVE,
    USB_STAGE_FAILED,
    USB_STAGE_UPDATING,
    USB_STAGES
} UsbStage;

/* The full-screen page of the two USB modes. rate, bits and volume are only shown for the DAC. */
typedef struct UsbPanel {
    bool dac;
    uint8_t stage;
    uint8_t bits;
    uint8_t volume;
    uint32_t rate;
} UsbPanel;

void usb_panel_draw(const UsbPanel *panel, Canvas *canvas);
