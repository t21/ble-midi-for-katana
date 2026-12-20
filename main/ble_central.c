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
#include "status_led.h"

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

#define RECONNECT_DELAY_US (1000 * 1000)

static ble_central_callbacks_t s_cbs;
static uint8_t s_own_addr_type;
static uint16_t s_conn = BLE_HS_CONN_HANDLE_NONE;
static ble_addr_t s_peer_id;      /* identity address of the connected amp */
static bool s_had_bond;           /* we had stored keys for this peer when we connected */
static bool s_discovery_started;
static bool s_subscribe_pending;  /* CCCD write refused until the link is encrypted */
static int s_failures;            /* consecutive connections that never became ready */
static uint16_t s_svc_start, s_svc_end;
static uint16_t s_chr_val, s_cccd;
static uint16_t s_mtu = 23;
static volatile bool s_ready;
static blemidi_decoder_t s_decoder;
static SemaphoreHandle_t s_tx_lock;
static esp_timer_handle_t s_rescan_timer;
static ble_addr_t s_last_adv_addr;
static uint8_t s_last_adv_type = 0xFF;
static int64_t s_last_not_conn_log;
static unsigned s_connect_attempt;
static unsigned s_connects, s_drops;
static int s_last_reason;
static ble_addr_t s_last_peer_id;   /* identity address of the last amp we connected to */
static bool s_have_last_peer;
static volatile bool s_scan_log;    /* log every advert heard (console "scan log on") */

static int gap_event(struct ble_gap_event *event, void *arg);
static void start_scan(void);
static void start_discovery(uint16_t conn);
static void write_cccd(uint16_t conn);

bool ble_central_is_ready(void) { return s_ready; }

static void reset_link_state(void)
{
    s_ready = false;
    s_conn = BLE_HS_CONN_HANDLE_NONE;
    s_had_bond = false;
    s_discovery_started = false;
    s_subscribe_pending = false;
    s_svc_start = s_svc_end = s_chr_val = s_cccd = 0;
    s_mtu = 23;
    blemidi_decoder_reset(&s_decoder);
}

static const char *addr_str(const ble_addr_t *a, char *buf)
{
    const uint8_t *v = a->val;
    sprintf(buf, "%02x:%02x:%02x:%02x:%02x:%02x (%s)", v[5], v[4], v[3], v[2], v[1], v[0],
            a->type == BLE_ADDR_PUBLIC ? "public" : "random");
    return buf;
}

static bool have_bond_with(const ble_addr_t *peer)
{
    struct ble_store_key_sec key = {.peer_addr = *peer};
    struct ble_store_value_sec val;
    return ble_store_read_peer_sec(&key, &val) == 0;
}

static void forget_peer(const char *why)
{
    char buf[40];
    ESP_LOGW(TAG, "%s: deleting our stored pairing with %s, will pair again", why, addr_str(&s_peer_id, buf));
    ble_store_util_delete_peer(&s_peer_id);
}

static void drop(uint16_t conn, const char *why)
{
    ESP_LOGE(TAG, "%s, disconnecting", why);
    ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM);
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

static bool link_encrypted(uint16_t conn)
{
    struct ble_gap_conn_desc d;
    return ble_gap_conn_find(conn, &d) == 0 && d.sec_state.encrypted;
}

static int on_subscribed(uint16_t conn, const struct ble_gatt_error *error, struct ble_gatt_attr *attr,
                         void *arg)
{
    int st = error->status;
    if ((st == BLE_HS_ATT_ERR(BLE_ATT_ERR_INSUFFICIENT_AUTHEN) || st == BLE_HS_ATT_ERR(BLE_ATT_ERR_INSUFFICIENT_ENC)) &&
        !link_encrypted(conn)) {
        /* Same as a phone: pair only when the amp asks for it. */
        ESP_LOGI(TAG, "amp requires encryption for notifications, pairing now");
        s_subscribe_pending = true;
        if (ble_gap_security_initiate(conn) != 0) {
            drop(conn, "could not start pairing");
        }
        return 0;
    }
    if (st != 0) {
        ESP_LOGE(TAG, "enabling notifications failed: status %d (0x%x)", st, st);
        drop(conn, "subscribe failed");
        return 0;
    }
    s_ready = true;
    s_failures = 0;
    s_connects++;
    ESP_LOGI(TAG, "BLE-MIDI link ready (MTU %u)", s_mtu);
    status_led_set(STATUS_READY);
    if (s_cbs.on_ready) {
        s_cbs.on_ready(s_cbs.ctx);
    }
    return 0;
}

static void write_cccd(uint16_t conn)
{
    static const uint8_t notify_on[2] = {0x01, 0x00};
    ESP_LOGI(TAG, "enabling notifications (CCCD handle %u)", s_cccd);
    if (ble_gattc_write_flat(conn, s_cccd, notify_on, sizeof(notify_on), on_subscribed, NULL) != 0) {
        drop(conn, "CCCD write could not start");
    }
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
        write_cccd(conn);
        return 0;
    }
    ESP_LOGE(TAG, "descriptor discovery failed (status %d)", error->status);
    drop(conn, "descriptor discovery failed");
    return 0;
}

static int on_chr(uint16_t conn, const struct ble_gatt_error *error, const struct ble_gatt_chr *chr, void *arg)
{
    if (error->status == 0 && chr) {
        char u[BLE_UUID_STR_LEN];
        ESP_LOGI(TAG, "  characteristic %s handle %u props 0x%02x", ble_uuid_to_str(&chr->uuid.u, u),
                 chr->val_handle, chr->properties);
        if (ble_uuid_cmp(&chr->uuid.u, &MIDI_CHR_UUID.u) == 0) {
            s_chr_val = chr->val_handle;
        }
        return 0;
    }
    if (error->status == BLE_HS_EDONE && s_chr_val) {
        ble_gattc_disc_all_dscs(conn, s_chr_val, s_svc_end, on_dsc, NULL);
        return 0;
    }
    ESP_LOGE(TAG, "MIDI characteristic not found (status %d)", error->status);
    drop(conn, "no MIDI characteristic");
    return 0;
}

static int on_svc(uint16_t conn, const struct ble_gatt_error *error, const struct ble_gatt_svc *svc, void *arg)
{
    if (error->status == 0 && svc) {
        char u[BLE_UUID_STR_LEN];
        ESP_LOGI(TAG, "service %s handles %u-%u", ble_uuid_to_str(&svc->uuid.u, u), svc->start_handle,
                 svc->end_handle);
        if (ble_uuid_cmp(&svc->uuid.u, &MIDI_SVC_UUID.u) == 0) {
            s_svc_start = svc->start_handle;
            s_svc_end = svc->end_handle;
        }
        return 0;
    }
    if (error->status == BLE_HS_EDONE && s_svc_start) {
        ble_gattc_disc_all_chrs(conn, s_svc_start, s_svc_end, on_chr, NULL);
    } else if (error->status == BLE_HS_EDONE) {
        drop(conn, "amp has no BLE-MIDI service");
    } else {
        ESP_LOGE(TAG, "service discovery failed (status %d)", error->status);
    }
    return 0;
}

static void start_discovery(uint16_t conn)
{
    if (s_discovery_started) {
        return;
    }
    s_discovery_started = true;
    ESP_LOGI(TAG, "discovering services");
    if (ble_gattc_disc_all_svcs(conn, on_svc, NULL) != 0) {
        drop(conn, "service discovery could not start");
    }
}

static int on_mtu(uint16_t conn, const struct ble_gatt_error *error, uint16_t mtu, void *arg)
{
    if (error->status == 0) {
        s_mtu = mtu;
        ESP_LOGI(TAG, "MTU %u", mtu);
    } else {
        ESP_LOGW(TAG, "MTU exchange failed (status %d), staying at 23", error->status);
    }
    if (!s_had_bond) {
        start_discovery(conn); /* not paired yet: discover first, pair when the amp asks */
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

/* Log one line per advertiser and advert type, at most every 2 s each, while scan logging is on. */
static void log_advert(const struct ble_gap_disc_desc *disc)
{
    static struct {
        ble_addr_t addr;
        uint8_t type;
        int64_t at;
    } seen[24];
    static unsigned next;
    int64_t now = esp_timer_get_time();
    int slot = -1;
    for (int i = 0; i < 24; i++) {
        if (seen[i].at && seen[i].type == disc->event_type && ble_addr_cmp(&seen[i].addr, &disc->addr) == 0) {
            slot = i;
            break;
        }
    }
    if (slot >= 0 && now - seen[slot].at < 2 * 1000 * 1000) {
        return;
    }
    if (slot < 0) {
        slot = (int)(next++ % 24);
        seen[slot].addr = disc->addr;
        seen[slot].type = disc->event_type;
    }
    seen[slot].at = now;

    static const char *TYPES[] = {"ADV_IND", "DIRECT_IND", "SCAN_IND", "NONCONN_IND", "SCAN_RSP"};
    struct ble_hs_adv_fields f;
    char name[32] = "";
    bool midi = false;
    if (ble_hs_adv_parse_fields(&f, disc->data, disc->length_data) == 0) {
        if (f.name) {
            size_t n = f.name_len < sizeof(name) - 1 ? f.name_len : sizeof(name) - 1;
            memcpy(name, f.name, n);
            name[n] = 0;
        }
        for (int i = 0; i < f.num_uuids128; i++) {
            midi |= ble_uuid_cmp(&f.uuids128[i].u, &MIDI_SVC_UUID.u) == 0;
        }
    }
    char buf[40];
    bool is_amp = s_have_last_peer && ble_addr_cmp(&s_last_peer_id, &disc->addr) == 0;
    ESP_LOGI(TAG, "heard %s %s rssi %d len %u name \"%s\"%s%s%s", addr_str(&disc->addr, buf),
             disc->event_type < 5 ? TYPES[disc->event_type] : "?", disc->rssi, disc->length_data, name,
             midi ? " [MIDI service]" : "", have_bond_with(&disc->addr) ? " [paired]" : "", is_amp ? " [OUR AMP]" : "");
}

void ble_central_scan_log(bool on)
{
    s_scan_log = on;
    ESP_LOGI(TAG, "scan log %s; scanning is %s", on ? "on" : "off", ble_gap_disc_active() ? "active" : "NOT active");
}

static void start_scan(void)
{
    if (s_conn != BLE_HS_CONN_HANDLE_NONE || ble_gap_disc_active() || ble_gap_conn_active()) {
        return;
    }
    struct ble_gap_disc_params p = {
        .passive = 0, /* active: the name is often only in the scan response */
        .filter_duplicates = 0, /* keep reporting, so a change to connectable is seen */
    };
    int rc = ble_gap_disc(s_own_addr_type, BLE_HS_FOREVER, &p, gap_event, NULL);
    if (rc != 0 && rc != BLE_HS_EALREADY) {
        ESP_LOGE(TAG, "scan start failed: %d", rc);
        status_led_set(STATUS_IDLE);
    } else {
        ESP_LOGI(TAG, "scanning for \"%s\"...", CONFIG_KB_TARGET_NAME_PREFIX);
        status_led_set(STATUS_SCANNING);
    }
}

static void rescan_cb(void *arg)
{
    start_scan();
}

static void schedule_rescan(void)
{
    esp_timer_stop(s_rescan_timer);
    esp_timer_start_once(s_rescan_timer, RECONNECT_DELAY_US);
}

/* ---------- GAP events ---------- */

static void log_sec_state(uint16_t conn)
{
    struct ble_gap_conn_desc d;
    if (ble_gap_conn_find(conn, &d) == 0) {
        ESP_LOGI(TAG, "security: encrypted=%d authenticated=%d bonded=%d key_size=%d", d.sec_state.encrypted,
                 d.sec_state.authenticated, d.sec_state.bonded, d.sec_state.key_size);
    }
}

static int gap_event(struct ble_gap_event *event, void *arg)
{
    char buf[40];

    switch (event->type) {
    case BLE_GAP_EVENT_DISC: {
        const struct ble_gap_disc_desc *disc = &event->disc;
        if (s_scan_log) {
            log_advert(disc);
        }
        /* The name may sit in the scan response, so remember each address's advertising type. */
        if (disc->event_type != BLE_HCI_ADV_RPT_EVTYPE_SCAN_RSP) {
            s_last_adv_addr = disc->addr;
            s_last_adv_type = disc->event_type;
        }
        /* After a dropped or failed connection the amp may advertise only to us (directed
         * advertising, no name in it), so also accept any advert from an amp we are paired with. */
        bool bonded_peer = have_bond_with(&disc->addr);
        if (!adv_matches(disc) && !bonded_peer) {
            return 0;
        }
        if (bonded_peer && disc->event_type == BLE_HCI_ADV_RPT_EVTYPE_DIR_IND) {
            ESP_LOGI(TAG, "paired amp %s is advertising directly to us", addr_str(&disc->addr, buf));
        }
        uint8_t type = disc->event_type;
        if (type == BLE_HCI_ADV_RPT_EVTYPE_SCAN_RSP) {
            type = ble_addr_cmp(&s_last_adv_addr, &disc->addr) == 0 ? s_last_adv_type : 0xFF;
        }
        bool connectable = type == BLE_HCI_ADV_RPT_EVTYPE_ADV_IND || type == BLE_HCI_ADV_RPT_EVTYPE_DIR_IND;
        if (!connectable) {
            int64_t now = esp_timer_get_time();
            if (now - s_last_not_conn_log > 10 * 1000 * 1000) {
                s_last_not_conn_log = now;
                ESP_LOGW(TAG, "amp %s is advertising but not accepting connections (type %d). Press its "
                              "Bluetooth button so the light blinks.", addr_str(&disc->addr, buf), type);
            }
            return 0;
        }
        /* Interval choices: the first one connected on the first hardware test; the second is
         * NimBLE's default (30-50 ms). Alternate after each failed attempt. */
        static const uint16_t itvl[][2] = {{CONFIG_KB_BLE_CONN_ITVL_MIN, CONFIG_KB_BLE_CONN_ITVL_MAX}, {24, 40}};
        const uint16_t *iv = itvl[s_connect_attempt % 2];
        ESP_LOGI(TAG, "found amp %s, rssi %d, connecting (interval %u-%u x 1.25 ms)", addr_str(&disc->addr, buf),
                 disc->rssi, iv[0], iv[1]);
        ble_gap_disc_cancel();
        const struct ble_gap_conn_params cp = {
            .scan_itvl = 0x0010,
            .scan_window = 0x0010,
            .itvl_min = iv[0],
            .itvl_max = iv[1],
            .latency = 0,
            .supervision_timeout = 400, /* 4 s */
            .min_ce_len = 0,
            .max_ce_len = 0,
        };
        int rc = ble_gap_connect(s_own_addr_type, &disc->addr, 10000, &cp, gap_event, NULL);
        if (rc == 0) {
            status_led_set(STATUS_CONNECTING);
        } else {
            ESP_LOGE(TAG, "connect failed: %d", rc);
            status_led_set(STATUS_ERROR);
            status_led_set(STATUS_IDLE);
            schedule_rescan();
        }
        return 0;
    }

    case BLE_GAP_EVENT_DISC_COMPLETE:
        if (s_conn == BLE_HS_CONN_HANDLE_NONE && !ble_gap_conn_active()) {
            status_led_set(STATUS_IDLE);
            schedule_rescan();
        }
        return 0;

    case BLE_GAP_EVENT_CONNECT: {
        if (event->connect.status != 0) {
            s_connect_attempt++;
            ESP_LOGW(TAG, "connection attempt failed: %d%s", event->connect.status,
                     event->connect.status == BLE_HS_ETIMEOUT ? " (timeout: the amp did not answer)" : "");
            status_led_set(STATUS_ERROR);
            status_led_set(STATUS_IDLE); /* red for 3 s, then the next scan takes over */
            schedule_rescan();
            return 0;
        }
        s_conn = event->connect.conn_handle;
        struct ble_gap_conn_desc d;
        ble_gap_conn_find(s_conn, &d);
        s_peer_id = d.peer_id_addr;
        s_last_peer_id = d.peer_id_addr;
        s_have_last_peer = true;
        s_had_bond = have_bond_with(&s_peer_id);
        ESP_LOGI(TAG, "connected (interval %u x 1.25 ms, timeout %u x 10 ms), %s", d.conn_itvl,
                 d.supervision_timeout, s_had_bond ? "known amp, encrypting" : "not paired yet");
        ble_gattc_exchange_mtu(s_conn, on_mtu, NULL);
        if (s_had_bond) {
            ble_gap_security_initiate(s_conn); /* reconnect with the stored keys, like a phone does */
        }
        return 0;
    }

    case BLE_GAP_EVENT_ENC_CHANGE:
        if (event->enc_change.status != 0) {
            ESP_LOGE(TAG, "encryption/pairing failed: status %d (0x%x)", event->enc_change.status,
                     event->enc_change.status);
            if (s_had_bond) {
                forget_peer("stored keys rejected");
            }
            status_led_set(STATUS_ERROR);
            drop(event->enc_change.conn_handle, "no encryption");
            return 0;
        }
        ESP_LOGI(TAG, "link encrypted");
        log_sec_state(event->enc_change.conn_handle);
        if (s_subscribe_pending && s_cccd) {
            s_subscribe_pending = false;
            write_cccd(event->enc_change.conn_handle);
        } else {
            start_discovery(event->enc_change.conn_handle);
        }
        return 0;

    case BLE_GAP_EVENT_REPEAT_PAIRING: {
        /* The amp forgot us (e.g. it was reset): drop our old bond and pair again. */
        struct ble_gap_conn_desc desc;
        ble_gap_conn_find(event->repeat_pairing.conn_handle, &desc);
        ble_store_util_delete_peer(&desc.peer_id_addr);
        ESP_LOGW(TAG, "amp asked to pair again, replacing old keys");
        return BLE_GAP_REPEAT_PAIRING_RETRY;
    }

    case BLE_GAP_EVENT_NOTIFY_RX: {
        uint8_t data[512];
        uint16_t len = 0;
        if (ble_hs_mbuf_to_flat(event->notify_rx.om, data, sizeof(data), &len) != 0) {
            return 0;
        }
#if CONFIG_KB_LOG_BLE_RX
        ESP_LOGI(TAG, "rx handle %u, %u bytes:", event->notify_rx.attr_handle, len);
        ESP_LOG_BUFFER_HEX_LEVEL(TAG, data, len, ESP_LOG_INFO);
#endif
        if (event->notify_rx.attr_handle == s_chr_val) {
            blemidi_decode_packet(&s_decoder, data, len);
        }
        return 0;
    }

    case BLE_GAP_EVENT_MTU:
        s_mtu = event->mtu.value;
        return 0;

    case BLE_GAP_EVENT_CONN_UPDATE: {
        struct ble_gap_conn_desc d;
        if (event->conn_update.status == 0 && ble_gap_conn_find(event->conn_update.conn_handle, &d) == 0) {
            ESP_LOGI(TAG, "connection parameters now: interval %u x 1.25 ms, latency %u, timeout %u x 10 ms",
                     d.conn_itvl, d.conn_latency, d.supervision_timeout);
        } else {
            ESP_LOGW(TAG, "connection parameter update failed: %d", event->conn_update.status);
        }
        return 0;
    }

    case BLE_GAP_EVENT_L2CAP_UPDATE_REQ:
    case BLE_GAP_EVENT_CONN_UPDATE_REQ: {
        const struct ble_gap_upd_params *p = event->conn_update_req.peer_params;
        struct ble_gap_conn_desc d;
        bool in_range = ble_gap_conn_find(event->conn_update_req.conn_handle, &d) == 0 &&
                        d.conn_itvl >= p->itvl_min && d.conn_itvl <= p->itvl_max;
#if CONFIG_KB_BLE_ACCEPT_PARAM_UPDATES
        bool accept = !in_range;
#else
        bool accept = false;
#endif
        ESP_LOGI(TAG, "amp requests interval %u-%u x 1.25 ms, latency %u, timeout %u x 10 ms (now %u): %s",
                 p->itvl_min, p->itvl_max, p->latency, p->supervision_timeout, d.conn_itvl,
                 accept ? "accepting" : (in_range ? "already in range, declining" : "declining"));
        return accept ? 0 : BLE_ERR_CONN_PARMS;
    }

    case BLE_GAP_EVENT_PHY_UPDATE_COMPLETE:
        ESP_LOGI(TAG, "PHY update: status %d, tx %u, rx %u", event->phy_updated.status, event->phy_updated.tx_phy,
                 event->phy_updated.rx_phy);
        return 0;

    case BLE_GAP_EVENT_DISCONNECT: {
        int reason = event->disconnect.reason;
        ESP_LOGW(TAG, "disconnected (reason 0x%x)", reason);
        bool was_ready = s_ready;
        s_drops++;
        s_last_reason = reason;
        if (reason == BLE_HS_HCI_ERR(BLE_ERR_CONN_TERM_MIC) && s_had_bond) {
            forget_peer("amp rejected our stored keys (MIC failure)");
        } else if (reason == BLE_HS_HCI_ERR(BLE_ERR_CONN_SPVN_TMO)) {
            ESP_LOGW(TAG, "link lost (supervision timeout): amp out of range, busy, or it dropped us");
        }
        reset_link_state();
        status_led_set(STATUS_ERROR);
        status_led_set(STATUS_IDLE); /* red for 3 s, then the next scan takes over */
        if (!was_ready && ++s_failures >= 3) {
            ESP_LOGW(TAG, "%d failed attempts in a row. Put the amp in Bluetooth pairing mode, and make sure no "
                          "phone or computer is connected to it.", s_failures);
        }
        if (s_cbs.on_lost) {
            s_cbs.on_lost(s_cbs.ctx);
        }
        schedule_rescan();
        return 0;
    }

    default:
        return 0;
    }
}

/* ---------- console and test hooks ---------- */

void ble_central_info(ble_central_info_t *out)
{
    *out = (ble_central_info_t){
        .ready = s_ready,
        .mtu = s_mtu,
        .connects = s_connects,
        .drops = s_drops,
        .failed_attempts = s_connect_attempt,
        .last_reason = s_last_reason,
    };
    uint16_t conn = s_conn;
    struct ble_gap_conn_desc d;
    if (conn != BLE_HS_CONN_HANDLE_NONE && ble_gap_conn_find(conn, &d) == 0) {
        out->connected = true;
        out->encrypted = d.sec_state.encrypted;
        out->interval = d.conn_itvl;
        out->bonded = have_bond_with(&d.peer_id_addr);
    }
}

esp_err_t ble_central_drop(void)
{
    uint16_t conn = s_conn;
    if (conn == BLE_HS_CONN_HANDLE_NONE) {
        return ESP_ERR_INVALID_STATE;
    }
    ESP_LOGW(TAG, "dropping the link on request (test)");
    return ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM) == 0 ? ESP_OK : ESP_FAIL;
}

esp_err_t ble_central_forget(void)
{
    if (!s_have_last_peer) {
        return ESP_ERR_NOT_FOUND;
    }
    char buf[40];
    ESP_LOGW(TAG, "deleting our stored pairing with %s on request (test)", addr_str(&s_last_peer_id, buf));
    return ble_store_util_delete_peer(&s_last_peer_id) == 0 ? ESP_OK : ESP_FAIL;
}

/* ---------- host lifecycle ---------- */

static void on_sync(void)
{
    ble_hs_util_ensure_addr(0);
    ble_hs_id_infer_auto(0, &s_own_addr_type);
#if CONFIG_KB_BLE_FORCE_1M_PHY
    ble_gap_set_prefered_default_le_phy(BLE_GAP_LE_PHY_1M_MASK, BLE_GAP_LE_PHY_1M_MASK);
#endif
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

    const esp_timer_create_args_t targs = {.callback = rescan_cb, .name = "ble_rescan"};
    esp_err_t err = esp_timer_create(&targs, &s_rescan_timer);
    if (err != ESP_OK) {
        return err;
    }

    err = nimble_port_init();
    if (err != ESP_OK) {
        return err;
    }
    ble_hs_cfg.sync_cb = on_sync;
    ble_hs_cfg.reset_cb = on_reset;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;

    /* "Just Works" pairing, like a phone running BOSS TONE STUDIO. */
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_NO_INPUT_OUTPUT;
    ble_hs_cfg.sm_bonding = CONFIG_KB_BLE_BONDING ? 1 : 0;
    ble_hs_cfg.sm_mitm = 0;
    ble_hs_cfg.sm_sc = CONFIG_KB_BLE_SECURE_CONNECTIONS ? 1 : 0;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;

    ble_store_config_init();

    nimble_port_freertos_init(host_task);
    return ESP_OK;
}
