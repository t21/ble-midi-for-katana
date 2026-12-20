#pragma once

#include "esp_err.h"

/* Start the serial console (list, get, set, read, write, channel, patch) on the console UART. */
esp_err_t console_start(void);
