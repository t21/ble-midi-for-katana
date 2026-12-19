/*
 * Test peer for the ble-midi-for-katana bridge, for a Waveshare ESP32-C6-Zero
 * (or any ESP32-C6 with native USB).
 *
 *   Mac --USB serial (raw MIDI bytes)--> C6-Zero --UART 31250 baud--> bridge "DIN IN"
 *   Mac <--USB serial--------------------  C6-Zero <--UART------------ bridge "DIN OUT"
 *
 * The C6 has no USB-MIDI device support, so the Mac side talks to /dev/cu.usbmodem*
 * with pyserial (tools/hil/midi_probe.py --serial ...). Bytes are passed through
 * unchanged in both directions; the Mac tools do the MIDI parsing.
 *
 * Wiring (3.3 V logic, no DIN parts): Zero GPIO21 -> bridge GPIO20, bridge GPIO21 -> Zero GPIO20, GND-GND.
 */
#include <stdint.h>

#include "driver/uart.h"
#include "driver/usb_serial_jtag.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"

#define MIDI_UART ((uart_port_t)CONFIG_TP_UART_NUM)
#define MIDI_BAUD 31250
#define BUF_SIZE 1024

static const char *TAG = "test_peer";

static void usb_to_midi_task(void *arg)
{
    uint8_t buf[64];
    for (;;) {
        int n = usb_serial_jtag_read_bytes(buf, sizeof(buf), portMAX_DELAY);
        if (n > 0) {
            uart_write_bytes(MIDI_UART, buf, (size_t)n);
        }
    }
}

static void midi_to_usb_task(void *arg)
{
    uint8_t buf[64];
    for (;;) {
        int n = uart_read_bytes(MIDI_UART, buf, sizeof(buf), pdMS_TO_TICKS(5));
        if (n > 0) {
            /* Don't block forever if no program on the Mac has the port open. */
            usb_serial_jtag_write_bytes(buf, (size_t)n, pdMS_TO_TICKS(20));
        }
    }
}

void app_main(void)
{
    usb_serial_jtag_driver_config_t usb_cfg = {
        .tx_buffer_size = BUF_SIZE,
        .rx_buffer_size = BUF_SIZE,
    };
    ESP_ERROR_CHECK(usb_serial_jtag_driver_install(&usb_cfg));

    const uart_config_t uart_cfg = {
        .baud_rate = MIDI_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    ESP_ERROR_CHECK(uart_driver_install(MIDI_UART, BUF_SIZE, BUF_SIZE, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(MIDI_UART, &uart_cfg));
    ESP_ERROR_CHECK(uart_set_pin(MIDI_UART, CONFIG_TP_TX_GPIO, CONFIG_TP_RX_GPIO, UART_PIN_NO_CHANGE,
                                 UART_PIN_NO_CHANGE));

    xTaskCreate(usb_to_midi_task, "usb2midi", 3072, NULL, 10, NULL);
    xTaskCreate(midi_to_usb_task, "midi2usb", 3072, NULL, 10, NULL);
    ESP_LOGI(TAG, "MIDI wire on UART%d: TX GPIO%d, RX GPIO%d", CONFIG_TP_UART_NUM, CONFIG_TP_TX_GPIO,
             CONFIG_TP_RX_GPIO);
}
