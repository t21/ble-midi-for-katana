/*
 * ble-midi-for-katana: 5-pin DIN MIDI <-> BLE-MIDI bridge for the BOSS KATANA-AIR / AIR EX.
 *
 *   DIN IN  --(UART)--> midi_stream --> [din_to_ble] --> BLE-MIDI framing --> amp
 *   amp --> BLE notifications --> blemidi decoder --> [ble_to_din] --> DIN OUT
 *
 * SysEx is passed through untouched in both directions, so a pedal (or a PC
 * behind a USB-MIDI interface) can send Roland DT1/RQ1 messages straight to the amp.
 */
#include <stdio.h>
#include <string.h>

#include "ble_central.h"
#include "din_midi.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/message_buffer.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "roland_sysex.h"
#include "sdkconfig.h"

static const char *TAG = "bridge";

#define MSG_BUFFER_BYTES 4096
#define MAX_MSG          MIDI_STREAM_SYSEX_MAX

static MessageBufferHandle_t s_din_to_ble;
static MessageBufferHandle_t s_ble_to_din;

static void log_hex(const char *prefix, const uint8_t *msg, size_t len)
{
    if (esp_log_level_get(TAG) < ESP_LOG_DEBUG) {
        return;
    }
    char line[3 * 48 + 8];
    size_t n = 0;
    for (size_t i = 0; i < len && n + 4 < sizeof(line); i++) {
        n += (size_t)snprintf(&line[n], sizeof(line) - n, "%02X ", msg[i]);
    }
    if (len * 3 >= sizeof(line) - 4) {
        snprintf(&line[n], sizeof(line) - n, "...");
    }
    ESP_LOGD(TAG, "%s (%u) %s", prefix, (unsigned)len, line);
}

/* ---- DIN -> BLE ---- */

static void on_din_msg(const uint8_t *msg, size_t len, void *ctx)
{
#if CONFIG_KB_FILTER_DIN_REALTIME
    if (len == 1 && (msg[0] == 0xFE || msg[0] == 0xF8)) {
        return; /* active sensing / clock: no use to the amp, and they eat BLE bandwidth */
    }
#endif
    if (xMessageBufferSend(s_din_to_ble, msg, len, 0) != len) {
        ESP_LOGW(TAG, "DIN->BLE buffer full, dropped %u bytes", (unsigned)len);
    }
}

static void din_to_ble_task(void *arg)
{
    static uint8_t msg[MAX_MSG];
    for (;;) {
        size_t len = xMessageBufferReceive(s_din_to_ble, msg, sizeof(msg), portMAX_DELAY);
        if (len == 0) {
            continue;
        }
        log_hex("DIN->amp", msg, len);
        if (!ble_central_is_ready()) {
            ESP_LOGW(TAG, "amp not connected, dropped message");
            continue;
        }
        if (ble_central_send(msg, len) != ESP_OK) {
            ESP_LOGW(TAG, "BLE send failed");
        }
    }
}

/* ---- BLE -> DIN ---- */

static void log_hex_info(const char *prefix, const uint8_t *msg, size_t len)
{
    char line[3 * 24 + 8];
    size_t n = 0;
    for (size_t i = 0; i < len && n + 4 < sizeof(line); i++) {
        n += (size_t)snprintf(&line[n], sizeof(line) - n, "%02X ", msg[i]);
    }
    ESP_LOGI(TAG, "%s: %s%s", prefix, line, len > 24 ? "..." : "");
}

static void handle_amp_sysex(const uint8_t *msg, size_t len)
{
    /* Identity reply: F0 7E <dev> 06 02 <man> <family x2> <number x2> <version x4> F7 */
    if (len >= 15 && msg[1] == 0x7E && msg[3] == 0x06 && msg[4] == 0x02) {
        log_hex_info("Identity reply", msg, len);
        return;
    }
    /* Roland exclusive: log the model ID the amp itself uses, whenever it changes. */
    static uint8_t last_model[4];
    roland_msg_t r;
    if (roland_parse(msg, len, &r) && memcmp(last_model, r.model.bytes, 4) != 0) {
        memcpy(last_model, r.model.bytes, 4);
        ESP_LOGI(TAG, "amp speaks Roland model ID %02X %02X %02X %02X (cmd %02X, addr %02X %02X %02X %02X)",
                 r.model.bytes[0], r.model.bytes[1], r.model.bytes[2], r.model.bytes[3], r.command, r.addr.bytes[0],
                 r.addr.bytes[1], r.addr.bytes[2], r.addr.bytes[3]);
    }
}

static void on_ble_msg(const uint8_t *msg, size_t len, void *ctx)
{
    if (len > 0 && msg[0] == 0xF0) {
        handle_amp_sysex(msg, len);
    }
    if (xMessageBufferSend(s_ble_to_din, msg, len, 0) != len) {
        ESP_LOGW(TAG, "BLE->DIN buffer full, dropped %u bytes", (unsigned)len);
    }
}

static void ble_to_din_task(void *arg)
{
    static uint8_t msg[MAX_MSG];
    for (;;) {
        size_t len = xMessageBufferReceive(s_ble_to_din, msg, sizeof(msg), portMAX_DELAY);
        if (len == 0) {
            continue;
        }
        log_hex("amp->DIN", msg, len);
#if CONFIG_KB_FORWARD_AMP_TO_DIN
        din_midi_send(msg, len);
#endif
    }
}

/* ---- link events ---- */

static roland_model_t configured_model(void)
{
    uint32_t m = CONFIG_KB_KATANA_MODEL_ID;
    roland_model_t model = {{(m >> 24) & 0x7F, (m >> 16) & 0x7F, (m >> 8) & 0x7F, m & 0x7F}};
    return model;
}

static void on_ready(void *ctx)
{
    uint8_t buf[32];
    size_t n = midi_build_identity_request(buf, sizeof(buf), 0x7F);
    ble_central_send(buf, n);

#if CONFIG_KB_EDITOR_MODE_ON_CONNECT
    /* Editor mode makes the amp accept DT1/RQ1 and report knob changes. */
    n = katana_build_editor_mode(buf, sizeof(buf), configured_model(), true);
    ble_central_send(buf, n);
#endif
    ESP_LOGI(TAG, "amp connected");
}

static void on_lost(void *ctx)
{
    ESP_LOGW(TAG, "amp connection lost");
}

void app_main(void)
{
    esp_err_t err = nvs_flash_init(); /* bonds are stored in NVS */
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    s_din_to_ble = xMessageBufferCreate(MSG_BUFFER_BYTES);
    s_ble_to_din = xMessageBufferCreate(MSG_BUFFER_BYTES);
    configASSERT(s_din_to_ble && s_ble_to_din);

    xTaskCreate(din_to_ble_task, "din2ble", 4096, NULL, 9, NULL);
    xTaskCreate(ble_to_din_task, "ble2din", 4096, NULL, 9, NULL);

    ESP_ERROR_CHECK(din_midi_start(on_din_msg, NULL));

    const ble_central_callbacks_t cbs = {
        .on_msg = on_ble_msg,
        .on_ready = on_ready,
        .on_lost = on_lost,
    };
    ESP_ERROR_CHECK(ble_central_start(&cbs));
}
