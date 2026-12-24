#pragma once

#include <stdbool.h>

#include "msc.h"
#include "usb_audio.h"

bool usb_cable_present(void);
typedef void (*UsbAudioSink)(UsbAudioFormat format, const uint8_t *packet, uint32_t length);

bool usb_start(MscDisk disk);
bool usb_start_audio(UsbAudioSink sink);
bool usb_audio_stream(UsbAudioFormat *format);
void usb_poll(void);
void usb_stop(void);
bool usb_configured(void);
bool usb_ejected(void);
