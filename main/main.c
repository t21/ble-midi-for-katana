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
#include "bridge.h"
#include "console.h"
#include "din_midi.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/message_buffer.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "katana_params.h"
#include "nvs_flash.h"
#include "roland_sysex.h"
#include "sdkconfig.h"
#include "status_led.h"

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

/* Copy of the amp's active patch, filled by the dump on connect and by the amp's change reports. */
static katana_patch_t s_patch;
static volatile bool s_dumping;
static volatile bool s_quiet; /* console sweep running: no per-message logging */
static volatile int s_dump_block = -1;
static SemaphoreHandle_t s_dump_sem;
static TaskHandle_t s_connect_task;

#define NOTIFY_CONNECTED 0x01
#define NOTIFY_REREAD    0x02

static const char *const CHANNEL_NAMES[] = {"Panel", "A1", "A2", "A3", "B1", "B2", "B3"};

static void log_amp_change(const roland_msg_t *r)
{
    const uint8_t *a = r->addr.bytes;
    if (a[0] == 0x60 && a[1] == 0x00) {
        const katana_param_t *p = katana_param_at(a[2], a[3]);
        if (p) {
            ESP_LOGI(TAG, "amp: %s = %d   (60 00 %02X %02X)", p->name, katana_patch_value(&s_patch, p), a[2], a[3]);
        } else {
            ESP_LOGI(TAG, "amp: UNMAPPED 60 00 %02X %02X = %02X%s", a[2], a[3], r->data_len ? r->data[0] : 0,
                     r->data_len > 1 ? " ..." : "");
        }
    } else if (memcmp(a, KATANA_ADDR_CHANNEL.bytes, 4) == 0 && r->data_len == 2 && r->data[1] < 7) {
        ESP_LOGI(TAG, "amp: channel = %s", CHANNEL_NAMES[r->data[1]]);
    } else if (a[0] == 0x00 && a[1] == 0x00 && a[2] == 0x04 && r->data_len == 1) {
        ESP_LOGI(TAG, "amp: panel 00 00 04 %02X = %d", a[3], r->data[0]);
    } else {
        ESP_LOGI(TAG, "amp: %02X %02X %02X %02X = %02X%s (%u bytes)", a[0], a[1], a[2], a[3],
                 r->data_len ? r->data[0] : 0, r->data_len > 1 ? " ..." : "", (unsigned)r->data_len);
    }
}

static void handle_amp_sysex(const uint8_t *msg, size_t len)
{
    /* Identity reply: F0 7E <dev> 06 02 <man> <family x2> <number x2> <version x4> F7 */
    if (len >= 15 && msg[1] == 0x7E && msg[3] == 0x06 && msg[4] == 0x02) {
        log_hex_info("Identity reply", msg, len);
        return;
    }
    roland_msg_t r;
    if (!roland_parse(msg, len, s_model.len, &r) || memcmp(r.model.bytes, s_model.bytes, s_model.len) != 0) {
        log_hex_info("amp SysEx (not for our model ID)", msg, len);
        return;
    }
    if (r.command != ROLAND_CMD_DT1) {
        return;
    }
    if (katana_patch_apply(&s_patch, r.addr, r.data, r.data_len)) {
        if (s_dumping && r.addr.bytes[2] == s_dump_block) {
            xSemaphoreGive(s_dump_sem);
        }
        if (s_dumping) {
            return; /* the dump is printed as a whole when complete */
        }
    }
    if (!s_quiet) {
        log_amp_change(&r);
    }
    if (memcmp(r.addr.bytes, KATANA_ADDR_CHANNEL.bytes, 4) == 0 && s_connect_task) {
        xTaskNotify(s_connect_task, NOTIFY_REREAD, eSetBits); /* new channel, new patch */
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

static roland_model_t model_from_config(void)
{
    const uint32_t m = CONFIG_KB_KATANA_MODEL_ID;
    roland_model_t model = {.len = CONFIG_KB_KATANA_MODEL_ID_LEN};
    for (uint8_t i = 0; i < model.len; i++) {
        model.bytes[i] = (m >> (8 * (model.len - 1 - i))) & 0x7F;
    }
    return model;
}

#if CONFIG_KB_READ_PATCH
/* Read the active patch block by block (19 x 128 bytes) and log every named parameter. */
static void read_patch(void)
{
    uint8_t buf[32];
    katana_patch_clear(&s_patch);
    s_dumping = true;
    int missing = 0;
    for (int b = 0; b < KATANA_PATCH_BLOCKS && ble_central_is_ready(); b++) {
        xSemaphoreTake(s_dump_sem, 0);
        s_dump_block = b;
        size_t n = roland_build_rq1(buf, sizeof(buf), ROLAND_DEFAULT_DEVICE_ID, s_model,
                                    (roland_addr_t){{0x60, 0x00, (uint8_t)b, 0x00}}, KATANA_PATCH_BLOCK_SIZE);
        ble_central_send(buf, n);
        if (xSemaphoreTake(s_dump_sem, pdMS_TO_TICKS(1500)) != pdTRUE) {
            missing++;
        }
        vTaskDelay(pdMS_TO_TICKS(50)); /* let a reply split over several messages finish */
    }
    s_dump_block = -1;
    s_dumping = false;

    char name[17];
    katana_patch_name(&s_patch, name);
    ESP_LOGI(TAG, "patch \"%s\": %d of %d blocks received. Type 'list <text>' to see values.", name,
             KATANA_PATCH_BLOCKS - missing, KATANA_PATCH_BLOCKS);
}
#endif

/*
 * Runs on every connect, in the order BOSS TONE STUDIO uses: identity request, editor mode
 * on (the amp then reports knob changes as DT1), a read of the current channel, then the patch.
 */
static void connect_task(void *arg)
{
    for (;;) {
        uint32_t bits = 0;
        xTaskNotifyWait(0, UINT32_MAX, &bits, portMAX_DELAY);
        if (bits & NOTIFY_CONNECTED) {
            vTaskDelay(pdMS_TO_TICKS(300));
            uint8_t buf[32];
            size_t n = midi_build_identity_request(buf, sizeof(buf), 0x7F);
            ble_central_send(buf, n);
            vTaskDelay(pdMS_TO_TICKS(300));
#if CONFIG_KB_EDITOR_MODE_ON_CONNECT
            n = katana_build_editor_mode(buf, sizeof(buf), s_model, true);
            ble_central_send(buf, n);
            vTaskDelay(pdMS_TO_TICKS(100));
            n = roland_build_rq1(buf, sizeof(buf), ROLAND_DEFAULT_DEVICE_ID, s_model, KATANA_ADDR_CHANNEL, 2);
            ble_central_send(buf, n); /* answer: DT1 00 01 00 00 = 00 <channel> */
            vTaskDelay(pdMS_TO_TICKS(300));
#endif
        }
#if CONFIG_KB_READ_PATCH
        vTaskDelay(pdMS_TO_TICKS(200)); /* let a channel switch settle */
        xTaskNotifyStateClear(NULL);
        ulTaskNotifyValueClear(NULL, UINT32_MAX);
        read_patch();
#endif
    }
}

roland_model_t bridge_model(void)
{
    return s_model;
}

katana_patch_t *bridge_patch(void)
{
    return &s_patch;
}

void bridge_set_quiet(bool quiet)
{
    s_quiet = quiet;
}

void bridge_reread_patch(void)
{
    xTaskNotify(s_connect_task, NOTIFY_REREAD, eSetBits);
}

static void on_ready(void *ctx)
{
    ESP_LOGI(TAG, "amp connected");
    xTaskNotify(s_connect_task, NOTIFY_CONNECTED, eSetBits);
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

    s_model = model_from_config();
    s_dump_sem = xSemaphoreCreateBinary();
    xTaskCreate(din_to_ble_task, "din2ble", 4096, NULL, 9, NULL);
    xTaskCreate(connect_task, "connect", 4096, NULL, 8, &s_connect_task);

    xTaskCreate(ble_to_din_task, "ble2din", 4096, NULL, 9, NULL);

    ESP_ERROR_CHECK(din_midi_start(on_din_msg, NULL));

    const ble_central_callbacks_t cbs = {
        .on_msg = on_ble_msg,
        .on_ready = on_ready,
        .on_lost = on_lost,
    };
    status_led_start(); /* optional: logs a warning if the LED pin is not usable */
    ESP_ERROR_CHECK(ble_central_start(&cbs));
    ESP_ERROR_CHECK(console_start());
}
