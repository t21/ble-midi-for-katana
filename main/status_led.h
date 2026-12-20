/* Bridge status on the N8's onboard RGB LED (a WS2812 on CONFIG_KB_STATUS_LED_GPIO). */
#pragma once

#include "esp_err.h"

typedef enum {
    STATUS_IDLE,       /* off: not scanning */
    STATUS_SCANNING,   /* blinking blue */
    STATUS_CONNECTING, /* fast blinking blue: connecting, pairing, discovering */
    STATUS_READY,      /* green: connected, BLE-MIDI link ready */
    STATUS_ERROR,      /* red for 3 s: pairing/encryption failed or link lost */
} status_t;

esp_err_t status_led_start(void);
void status_led_set(status_t status);
