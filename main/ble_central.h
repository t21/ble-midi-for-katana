/*
 * BLE-MIDI central: scans for the amp ("KATANA-AIR MIDI" or any device that
 * advertises the BLE-MIDI service), connects, pairs/bonds (the amp only
 * accepts notifications on an encrypted link), subscribes to the MIDI
 * characteristic and exchanges MIDI messages.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "midi_stream.h"

typedef struct {
    midi_stream_msg_cb on_msg;   /* complete MIDI message received from the amp */
    void (*on_ready)(void *ctx); /* link encrypted and notifications enabled */
    void (*on_lost)(void *ctx);  /* disconnected; scanning again */
    void *ctx;
} ble_central_callbacks_t;

esp_err_t ble_central_start(const ble_central_callbacks_t *cbs);

bool ble_central_is_ready(void);

/* Frame and write one complete MIDI message (SysEx included) to the amp. */
esp_err_t ble_central_send(const uint8_t *msg, size_t len);
