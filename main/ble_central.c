#include "ble_central.h"

#include <string.h>

#include "blemidi.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "sdkconfig.h"

void ble_store_config_init(void);

static const char *TAG = "ble";

/* 03B80E5A-EDE8-4B33-A751-6CE34EC4C700, little-endian */
static const ble_uuid128_t MIDI_SVC_UUID =
    BLE_UUID128_INIT(0x00, 0xc7, 0xc4, 0x4e, 0xe3, 0x6c, 0x51, 0xa7,
                     0x33, 0x4b, 0xe8, 0xed, 0x5a, 0x0e, 0xb8, 0x03);
/* 7772E5DB-3868-4112-A1A9-F2669D106BF3, little-endian */
static const ble_uuid128_t MIDI_CHR_UUID =
    BLE_UUID128_INIT(0xf3, 0x6b, 0x10, 0x9d, 0x66, 0xf2, 0xa9, 0xa1,
                     0x12, 0x41, 0x68, 0x38, 0xdb, 0xe5, 0x72, 0x77);

static ble_central_callbacks_t s_cbs;
static uint8_t s_own_addr_type;
static uint16_t s_conn = BLE_HS_CONN_HANDLE_NONE;
static uint16_t s_svc_start, s_svc_end;
static uint16_t s_chr_val, s_cccd;
static uint16_t s_mtu = 23;
static volatile bool s_ready;
static blemidi_decoder_t s_decoder;
static SemaphoreHandle_t s_tx_lock;

static int gap_event(struct ble_gap_event *event, void *arg);
static void start_scan(void);

bool ble_central_is_ready(void) { return s_ready; }

static void reset_link_state(void)
{
    s_ready = false;
    s_conn = BLE_HS_CONN_HANDLE_NONE;
    s_svc_start = s_svc_end = s_chr_val = s_cccd = 0;
    s_mtu = 23;
    blemidi_decoder_reset(&s_decoder);
}

/* ---------- sending ---------- */

typedef struct {
    uint16_t conn;
    uint16_t handle;
    bool failed;
} write_ctx_t;

static bool write_packet(const uint8_t *pkt, size_t len, void *arg)
{
    write_ctx_t *w = arg;
    for (int attempt = 0; attempt < 20; attempt++) {
        int rc = ble_gattc_write_no_rsp_flat(w->conn, w->handle, pkt, (uint16_t)len);
        if (rc == 0) {
            return true;
        }
        if (rc != BLE_HS_ENOMEM && rc != BLE_HS_EBUSY) {
            ESP_LOGW(TAG, "write failed rc=%d", rc);
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(5)); /* controller buffers full; back off */
    }
    w->failed = true;
    return false;
}

esp_err_t ble_central_send(const uint8_t *msg, size_t len)
{
    if (!s_ready) {
        return ESP_ERR_INVALID_STATE;
    }
    xSemaphoreTake(s_tx_lock, portMAX_DELAY);
    write_ctx_t w = {.conn = s_conn, .handle = s_chr_val};
    size_t max_packet = (size_t)s_mtu - 3;
    if (max_packet > CONFIG_KB_BLE_MAX_PACKET) {
        max_packet = CONFIG_KB_BLE_MAX_PACKET;
    }
    uint16_t ts = (uint16_t)((esp_timer_get_time() / 1000) & 0x1FFF);
    int n = blemidi_encode(msg, len, ts, max_packet, write_packet, &w);
    xSemaphoreGive(s_tx_lock);
    return (n > 0 && !w.failed) ? ESP_OK : ESP_FAIL;
}

/* ---------- GATT discovery and subscription ---------- */

static int on_subscribed(uint16_t conn, const struct ble_gatt_error *error, struct ble_gatt_attr *attr,
                         void *arg)
{
    if (error->status != 0) {
        ESP_LOGE(TAG, "enabling notifications failed: %d", error->status);
        ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM);
        return 0;
    }
    s_ready = true;
    ESP_LOGI(TAG, "BLE-MIDI link ready (MTU %u)", s_mtu);
    if (s_cbs.on_ready) {
        s_cbs.on_ready(s_cbs.ctx);
    }
    return 0;
}

static int on_dsc(uint16_t conn, const struct ble_gatt_error *error, uint16_t chr_val_handle,
                  const struct ble_gatt_dsc *dsc, void *arg)
{
    if (error->status == 0 && dsc) {
        if (ble_uuid_cmp(&dsc->uuid.u, BLE_UUID16_DECLARE(BLE_GATT_DSC_CLT_CFG_UUID16)) == 0) {
            s_cccd = dsc->handle;
        }
        return 0;
    }
    if (error->status == BLE_HS_EDONE) {
        if (!s_cccd) {
            s_cccd = s_chr_val + 1; /* usual layout */
        }
        static const uint8_t notify_on[2] = {0x01, 0x00};
        ble_gattc_write_flat(conn, s_cccd, notify_on, sizeof(notify_on), on_subscribed, NULL);
        return 0;
    }
    ESP_LOGE(TAG, "descriptor discovery failed: %d", error->status);
    ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM);
    return 0;
}

static int on_chr(uint16_t conn, const struct ble_gatt_error *error, const struct ble_gatt_chr *chr, void *arg)
{
    if (error->status == 0 && chr) {
        s_chr_val = chr->val_handle;
        return 0;
    }
    if (error->status == BLE_HS_EDONE && s_chr_val) {
        ble_gattc_disc_all_dscs(conn, s_chr_val, s_svc_end, on_dsc, NULL);
        return 0;
    }
    ESP_LOGE(TAG, "MIDI characteristic not found (%d)", error->status);
    ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM);
    return 0;
}

static int on_svc(uint16_t conn, const struct ble_gatt_error *error, const struct ble_gatt_svc *svc, void *arg)
{
    if (error->status == 0 && svc) {
        s_svc_start = svc->start_handle;
        s_svc_end = svc->end_handle;
        return 0;
    }
    if (error->status == BLE_HS_EDONE && s_svc_start) {
        ble_gattc_disc_chrs_by_uuid(conn, s_svc_start, s_svc_end, &MIDI_CHR_UUID.u, on_chr, NULL);
        return 0;
    }
    ESP_LOGE(TAG, "BLE-MIDI service not found (%d)", error->status);
    ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM);
    return 0;
}

static int on_mtu(uint16_t conn, const struct ble_gatt_error *error, uint16_t mtu, void *arg)
{
    if (error->status == 0) {
        s_mtu = mtu;
    }
    return 0;
}

/* ---------- scanning ---------- */

static bool adv_matches(const struct ble_gap_disc_desc *disc)
{
    struct ble_hs_adv_fields f;
    if (ble_hs_adv_parse_fields(&f, disc->data, disc->length_data) != 0) {
        return false;
    }
    const char *prefix = CONFIG_KB_TARGET_NAME_PREFIX;
    size_t plen = strlen(prefix);
    if (plen && f.name && f.name_len >= plen && strncasecmp((const char *)f.name, prefix, plen) == 0) {
        return true;
    }
#if CONFIG_KB_CONNECT_ANY_MIDI_DEVICE
    for (int i = 0; i < f.num_uuids128; i++) {
        if (ble_uuid_cmp(&f.uuids128[i].u, &MIDI_SVC_UUID.u) == 0) {
            return true;
        }
    }
#endif
    return false;
}

static void start_scan(void)
{
    struct ble_gap_disc_params p = {
        .passive = 0, /* active: the name is often only in the scan response */
        .filter_duplicates = 1,
    };
    int rc = ble_gap_disc(s_own_addr_type, BLE_HS_FOREVER, &p, gap_event, NULL);
    if (rc != 0 && rc != BLE_HS_EALREADY) {
        ESP_LOGE(TAG, "scan start failed: %d", rc);
    } else {
        ESP_LOGI(TAG, "scanning for \"%s\"...", CONFIG_KB_TARGET_NAME_PREFIX);
    }
}

/* ---------- GAP events ---------- */

static int gap_event(struct ble_gap_event *event, void *arg)
{
    switch (event->type) {
    case BLE_GAP_EVENT_DISC:
        if (adv_matches(&event->disc)) {
            ESP_LOGI(TAG, "found amp, connecting");
            ble_gap_disc_cancel();
            int rc = ble_gap_connect(s_own_addr_type, &event->disc.addr, 30000, NULL, gap_event, NULL);
            if (rc != 0) {
                ESP_LOGE(TAG, "connect failed: %d", rc);
                start_scan();
            }
        }
        return 0;

    case BLE_GAP_EVENT_DISC_COMPLETE:
        if (s_conn == BLE_HS_CONN_HANDLE_NONE) {
            start_scan();
        }
        return 0;

    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status != 0) {
            ESP_LOGW(TAG, "connection failed: %d", event->connect.status);
            start_scan();
            return 0;
        }
        s_conn = event->connect.conn_handle;
        ESP_LOGI(TAG, "connected, starting encryption/pairing");
        ble_gattc_exchange_mtu(s_conn, on_mtu, NULL);
        /* The amp rejects CCCD writes on an unencrypted link, so encrypt first. */
        ble_gap_security_initiate(s_conn);
        return 0;

    case BLE_GAP_EVENT_ENC_CHANGE:
        if (event->enc_change.status != 0) {
            ESP_LOGE(TAG, "encryption failed: %d (put the amp in pairing mode?)", event->enc_change.status);
            ble_gap_terminate(event->enc_change.conn_handle, BLE_ERR_REM_USER_CONN_TERM);
            return 0;
        }
        ESP_LOGI(TAG, "link encrypted, discovering BLE-MIDI service");
        ble_gattc_disc_svc_by_uuid(s_conn, &MIDI_SVC_UUID.u, on_svc, NULL);
        return 0;

    case BLE_GAP_EVENT_REPEAT_PAIRING: {
        /* The amp forgot us (e.g. it was reset): drop our old bond and pair again. */
        struct ble_gap_conn_desc desc;
        ble_gap_conn_find(event->repeat_pairing.conn_handle, &desc);
        ble_store_util_delete_peer(&desc.peer_id_addr);
        return BLE_GAP_REPEAT_PAIRING_RETRY;
    }

    case BLE_GAP_EVENT_NOTIFY_RX:
        if (event->notify_rx.attr_handle == s_chr_val) {
            uint8_t buf[512];
            uint16_t len = 0;
            if (ble_hs_mbuf_to_flat(event->notify_rx.om, buf, sizeof(buf), &len) == 0) {
                blemidi_decode_packet(&s_decoder, buf, len);
            }
        }
        return 0;

    case BLE_GAP_EVENT_MTU:
        s_mtu = event->mtu.value;
        return 0;

    case BLE_GAP_EVENT_DISCONNECT:
        ESP_LOGW(TAG, "disconnected (reason 0x%x)", event->disconnect.reason);
        reset_link_state();
        if (s_cbs.on_lost) {
            s_cbs.on_lost(s_cbs.ctx);
        }
        start_scan();
        return 0;

    default:
        return 0;
    }
}

/* ---------- host lifecycle ---------- */

static void on_sync(void)
{
    ble_hs_util_ensure_addr(0);
    ble_hs_id_infer_auto(0, &s_own_addr_type);
    start_scan();
}

static void on_reset(int reason)
{
    ESP_LOGE(TAG, "NimBLE host reset, reason %d", reason);
}

static void host_task(void *param)
{
    nimble_port_run();
    nimble_port_freertos_deinit();
}

esp_err_t ble_central_start(const ble_central_callbacks_t *cbs)
{
    s_cbs = *cbs;
    s_tx_lock = xSemaphoreCreateMutex();
    blemidi_decoder_init(&s_decoder, cbs->on_msg, cbs->ctx);
    reset_link_state();

    esp_err_t err = nimble_port_init();
    if (err != ESP_OK) {
        return err;
    }
    ble_hs_cfg.sync_cb = on_sync;
    ble_hs_cfg.reset_cb = on_reset;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;

    /* "Just Works" pairing with bonding, like a phone running BOSS TONE STUDIO. */
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_NO_INPUT_OUTPUT;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_mitm = 0;
    ble_hs_cfg.sm_sc = 1; /* falls back to legacy pairing if the amp lacks Secure Connections */
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;

    ble_store_config_init();

    nimble_port_freertos_init(host_task);
    return ESP_OK;
}
