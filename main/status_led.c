#include "status_led.h"

#include "driver/rmt_encoder.h"
#include "driver/rmt_tx.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"

#if CONFIG_KB_STATUS_LED

static const char *TAG = "led";

#define RMT_HZ     10000000 /* 0.1 us per tick */
#define BRIGHTNESS 24       /* of 255: the onboard LED is very bright */

static rmt_channel_handle_t s_chan;
static rmt_encoder_handle_t s_enc;
static volatile status_t s_status = STATUS_IDLE;
static volatile TickType_t s_error_until;

static void show(uint8_t r, uint8_t g, uint8_t b)
{
#if CONFIG_KB_STATUS_LED_RGB_ORDER
    uint8_t grb[3] = {r, g, b}; /* this LED takes red first */
#else
    uint8_t grb[3] = {g, r, b}; /* WS2812 standard: green first */
#endif
    const rmt_transmit_config_t tx = {.loop_count = 0};
    if (rmt_transmit(s_chan, s_enc, grb, sizeof(grb), &tx) == ESP_OK) {
        rmt_tx_wait_all_done(s_chan, 100);
    }
    vTaskDelay(1); /* > 50 us low = latch */
}

static void led_task(void *arg)
{
    bool on = false;
    for (;;) {
        status_t st = s_status;
        if (xTaskGetTickCount() < s_error_until) {
            st = STATUS_ERROR;
        }
        on = !on;
        switch (st) {
        case STATUS_SCANNING:
            show(0, 0, on ? BRIGHTNESS : 0);
            vTaskDelay(pdMS_TO_TICKS(500));
            break;
        case STATUS_CONNECTING:
            show(0, 0, on ? BRIGHTNESS : 0);
            vTaskDelay(pdMS_TO_TICKS(120));
            break;
        case STATUS_READY:
            show(0, BRIGHTNESS, 0);
            vTaskDelay(pdMS_TO_TICKS(200));
            break;
        case STATUS_ERROR:
            show(BRIGHTNESS, 0, 0);
            vTaskDelay(pdMS_TO_TICKS(200));
            break;
        default:
            show(0, 0, 0);
            vTaskDelay(pdMS_TO_TICKS(200));
            break;
        }
    }
}

esp_err_t status_led_start(void)
{
    const rmt_tx_channel_config_t cc = {
        .gpio_num = CONFIG_KB_STATUS_LED_GPIO,
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = RMT_HZ,
        .mem_block_symbols = 48,
        .trans_queue_depth = 2,
    };
    esp_err_t err = rmt_new_tx_channel(&cc, &s_chan);
    if (err == ESP_OK) {
        /* WS2812: 0 = 0.3 us high + 0.9 us low, 1 = 0.9 us high + 0.3 us low */
        const rmt_bytes_encoder_config_t ec = {
            .bit0 = {.level0 = 1, .duration0 = 3, .level1 = 0, .duration1 = 9},
            .bit1 = {.level0 = 1, .duration0 = 9, .level1 = 0, .duration1 = 3},
            .flags.msb_first = 1,
        };
        err = rmt_new_bytes_encoder(&ec, &s_enc);
    }
    if (err == ESP_OK) {
        err = rmt_enable(s_chan);
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "status LED on GPIO%d not available: %s", CONFIG_KB_STATUS_LED_GPIO, esp_err_to_name(err));
        return err;
    }
    xTaskCreate(led_task, "led", 2048, NULL, 2, NULL);
    return ESP_OK;
}

void status_led_set(status_t status)
{
    if (status == STATUS_ERROR) {
        s_error_until = xTaskGetTickCount() + pdMS_TO_TICKS(3000);
        return;
    }
    s_status = status;
}

#else

esp_err_t status_led_start(void)
{
    return ESP_OK;
}

void status_led_set(status_t status)
{
    (void)status;
}

#endif
