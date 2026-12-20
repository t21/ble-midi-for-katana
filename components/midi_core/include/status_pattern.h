/*
 * What the status LED shows for each bridge state. Kept free of ESP-IDF so the host tests
 * can check it; main/status_led.c drives the LED from it.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    STATUS_IDLE,       /* off: not scanning */
    STATUS_SCANNING,   /* slow blinking blue */
    STATUS_CONNECTING, /* fast blinking blue: connecting, pairing, discovering */
    STATUS_READY,      /* steady green: connected, BLE-MIDI link ready */
    STATUS_ERROR,      /* red for 3 s: connection attempt failed, pairing failed or link lost */
} status_t;

#define STATUS_ERROR_MS 3000

typedef struct {
    uint8_t r, g, b;    /* colour while lit, 0-255 before brightness scaling */
    uint16_t period_ms; /* time per step; a blinking pattern toggles every step */
    bool blink;
} status_pattern_t;

/* Short name used in the log line "I (ms) led: <name>", which the hardware tests look for. */
const char *status_name(status_t s);

/* The state actually shown: red while an error is being shown, otherwise the current state. */
status_t status_shown(status_t current, bool error_active);

status_pattern_t status_pattern(status_t s);

/* Colour for one step of the pattern (lit = the "on" half of a blink). */
void status_colour(status_t s, bool lit, uint8_t *r, uint8_t *g, uint8_t *b);
