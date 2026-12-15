/* 5-pin DIN MIDI on a UART at 31250 baud. */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "midi_stream.h"

/* on_msg is called from the DIN RX task for every complete MIDI message received. */
esp_err_t din_midi_start(midi_stream_msg_cb on_msg, void *ctx);

/* Write one complete MIDI message to DIN OUT (thread safe). */
esp_err_t din_midi_send(const uint8_t *msg, size_t len);
