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

/* Link details for the console's "link" command and the connection tests. */
typedef struct {
    bool connected;      /* a BLE connection exists (it may not be ready yet) */
    bool ready;          /* encrypted and subscribed: MIDI flows */
    bool encrypted;
    bool bonded;         /* we hold stored keys for the connected amp */
    uint16_t mtu;
    uint16_t interval;   /* x 1.25 ms */
    unsigned connects;   /* links that became ready since boot */
    unsigned drops;      /* disconnects since boot */
    unsigned failed_attempts; /* connection attempts the amp never answered */
    int last_reason;     /* last disconnect reason (NimBLE code), 0 if none */
} ble_central_info_t;

void ble_central_info(ble_central_info_t *out);

/* Disconnect from the amp as if the link had been lost; the bridge reconnects by itself. */
esp_err_t ble_central_drop(void);

/* Delete the stored pairing with the amp, so the next connection pairs again. */
esp_err_t ble_central_forget(void);

/* Log every Bluetooth advert the N8 hears (address, type, signal, name), at most every 2 s per device. */
void ble_central_scan_log(bool on);
