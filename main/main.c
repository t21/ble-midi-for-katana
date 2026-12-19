/*
 * ble-midi-for-katana: 5-pin DIN MIDI <-> BLE-MIDI bridge for the BOSS KATANA-AIR / AIR EX.
 *
 *   DIN IN  --(UART)--> midi_stream --> [din_to_ble] --> BLE-MIDI framing --> amp
 *   amp --> BLE notifications --> blemidi decoder --> [ble_to_din] --> DIN OUT
 *
 * SysEx is passed through untouched in both directions, so a pedal (or a PC
 * behind a USB-MIDI interface) can send Roland DT1/RQ1 messages straight to the amp.
 */
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "ble_central.h"
#include "din_midi.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/message_buffer.h"
#include "freertos/semphr.h"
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

static SemaphoreHandle_t s_reply_sem;
static volatile bool s_probing;
static roland_model_t s_model; /* model ID used for bridge-generated SysEx */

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
    log_hex_info("amp SysEx", msg, len);
    roland_msg_t r;
    if (s_probing && roland_parse(msg, len, &r)) {
        xSemaphoreGive(s_reply_sem); /* any Roland reply counts as an answer */
    }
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

static roland_model_t model_from_u32(uint32_t m)
{
    roland_model_t model = {{(m >> 24) & 0x7F, (m >> 16) & 0x7F, (m >> 8) & 0x7F, m & 0x7F}};
    return model;
}

/*
 * Runs on every connect: identity request, then editor mode. With KB_PROBE_MODEL_ID it first
 * finds which Roland model ID the amp answers to (editor mode + RQ1 of the current channel
 * for each candidate) and keeps using that one.
 */
static void connect_task(void *arg)
{
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        vTaskDelay(pdMS_TO_TICKS(300));
        uint8_t buf[32];
        size_t n = midi_build_identity_request(buf, sizeof(buf), 0x7F);
        ble_central_send(buf, n);
        vTaskDelay(pdMS_TO_TICKS(300));

#if CONFIG_KB_PROBE_MODEL_ID
        static const uint32_t candidates[] = {CONFIG_KB_KATANA_MODEL_ID, 0x00000050, 0x0000050C, 0x00000C05,
                                              0x0000000C, 0x00000005, 0x00000033};
        static const uint8_t devices[] = {0x00, 0x10, 0x7F};
        bool found = false;
        s_probing = true;
        for (size_t d = 0; d < sizeof(devices) && !found; d++) {
            for (size_t i = 0; i < sizeof(candidates) / sizeof(candidates[0]) && ble_central_is_ready(); i++) {
                if (i > 0 && candidates[i] == candidates[0]) {
                    continue;
                }
                roland_model_t m = model_from_u32(candidates[i]);
                ESP_LOGI(TAG, "probe: device ID %02X, model ID %02X %02X %02X %02X", devices[d], m.bytes[0],
                         m.bytes[1], m.bytes[2], m.bytes[3]);
                xSemaphoreTake(s_reply_sem, 0); /* clear a stale answer */
                uint8_t on = 0x01;
                n = roland_build_dt1(buf, sizeof(buf), devices[d], m, KATANA_ADDR_EDITOR_MODE, &on, 1);
                ble_central_send(buf, n);
                vTaskDelay(pdMS_TO_TICKS(200));
                n = roland_build_rq1(buf, sizeof(buf), devices[d], m, KATANA_ADDR_CHANNEL, 2);
                ble_central_send(buf, n);
                if (xSemaphoreTake(s_reply_sem, pdMS_TO_TICKS(1000)) == pdTRUE) {
                    s_model = m;
                    found = true;
                    ESP_LOGW(TAG,
                             "probe: the amp answers to device ID %02X, model ID %02X %02X %02X %02X  <-- set "
                             "KB_KATANA_MODEL_ID to 0x%08" PRIX32,
                             devices[d], m.bytes[0], m.bytes[1], m.bytes[2], m.bytes[3], candidates[i]);
                    break;
                }
                ESP_LOGI(TAG, "probe: no answer");
            }
        }
        s_probing = false;
        if (!found) {
            ESP_LOGW(TAG, "probe: no candidate answered. Turn a knob on the amp and look for "
                          "'amp speaks Roland model ID' in this log.");
        }
#elif CONFIG_KB_EDITOR_MODE_ON_CONNECT
        /* Editor mode makes the amp accept DT1/RQ1 and report knob changes. */
        n = katana_build_editor_mode(buf, sizeof(buf), s_model, true);
        ble_central_send(buf, n);
#endif
    }
}

static TaskHandle_t s_connect_task;

static void on_ready(void *ctx)
{
    ESP_LOGI(TAG, "amp connected");
    xTaskNotifyGive(s_connect_task);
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

    s_model = model_from_u32(CONFIG_KB_KATANA_MODEL_ID);
    s_reply_sem = xSemaphoreCreateBinary();
    xTaskCreate(din_to_ble_task, "din2ble", 4096, NULL, 9, NULL);
    xTaskCreate(connect_task, "connect", 4096, NULL, 8, &s_connect_task);

    xTaskCreate(ble_to_din_task, "ble2din", 4096, NULL, 9, NULL);

    ESP_ERROR_CHECK(din_midi_start(on_din_msg, NULL));

    const ble_central_callbacks_t cbs = {
        .on_msg = on_ble_msg,
        .on_ready = on_ready,
        .on_lost = on_lost,
    };
    ESP_ERROR_CHECK(ble_central_start(&cbs));
}
