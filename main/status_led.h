/* Bridge status on the N8's onboard RGB LED (a WS2812 on CONFIG_KB_STATUS_LED_GPIO).
 * Every change is also logged with tag "led" ("I (ms) led: scanning"), which the connection tests check. */
#pragma once

#include "esp_err.h"
#include "status_pattern.h"

esp_err_t status_led_start(void);
void status_led_set(status_t status);

/* What the LED shows right now (red while an error is shown). */
status_t status_led_get(void);
