#include "din_midi.h"

#include "driver/uart.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "sdkconfig.h"

#define DIN_UART      ((uart_port_t)CONFIG_KB_DIN_UART_NUM)
#define DIN_BAUD      31250
#define DIN_RX_BUF    1024
#define DIN_TX_BUF    1024

static const char *TAG = "din";

static midi_stream_t s_stream;
static SemaphoreHandle_t s_tx_lock;

static void din_rx_task(void *arg)
{
    uint8_t buf[64];
    for (;;) {
        int n = uart_read_bytes(DIN_UART, buf, sizeof(buf), pdMS_TO_TICKS(20));
        if (n > 0) {
            midi_stream_feed_buf(&s_stream, buf, (size_t)n);
        }
    }
}

esp_err_t din_midi_start(midi_stream_msg_cb on_msg, void *ctx)
{
    const uart_config_t cfg = {
        .baud_rate = DIN_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    ESP_RETURN_ON_ERROR(uart_driver_install(DIN_UART, DIN_RX_BUF, DIN_TX_BUF, 0, NULL, 0), TAG, "install");
    ESP_RETURN_ON_ERROR(uart_param_config(DIN_UART, &cfg), TAG, "config");
    ESP_RETURN_ON_ERROR(uart_set_pin(DIN_UART, CONFIG_KB_DIN_TX_GPIO, CONFIG_KB_DIN_RX_GPIO,
                                     UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE),
                        TAG, "pins");

    s_tx_lock = xSemaphoreCreateMutex();
    midi_stream_init(&s_stream, on_msg, ctx);

    BaseType_t ok = xTaskCreate(din_rx_task, "din_rx", 4096, NULL, 10, NULL);
    if (ok != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI(TAG, "DIN MIDI on UART%d (RX GPIO%d, TX GPIO%d)", CONFIG_KB_DIN_UART_NUM,
             CONFIG_KB_DIN_RX_GPIO, CONFIG_KB_DIN_TX_GPIO);
    return ESP_OK;
}

esp_err_t din_midi_send(const uint8_t *msg, size_t len)
{
    if (!s_tx_lock) {
        return ESP_ERR_INVALID_STATE;
    }
    xSemaphoreTake(s_tx_lock, portMAX_DELAY);
    int n = uart_write_bytes(DIN_UART, msg, len);
    xSemaphoreGive(s_tx_lock);
    return n == (int)len ? ESP_OK : ESP_FAIL;
}
