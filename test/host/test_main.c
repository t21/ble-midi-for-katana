/*
 * Host unit tests for components/midi_core. No ESP-IDF needed:
 *   cmake -S test/host -B build-host && cmake --build build-host && ctest --test-dir build-host
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "blemidi.h"
#include "midi_stream.h"
#include "katana_params.h"
#include "roland_sysex.h"
#include "status_pattern.h"

static int g_failures;
static int g_checks;

#define CHECK(cond)                                                                \
    do {                                                                           \
        g_checks++;                                                                \
        if (!(cond)) {                                                             \
            g_failures++;                                                          \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
        }                                                                          \
    } while (0)

#define CHECK_BYTES(got, got_len, ...)                                    \
    do {                                                                  \
        const uint8_t exp_[] = {__VA_ARGS__};                             \
        CHECK((got_len) == sizeof(exp_));                                 \
        CHECK((got_len) == sizeof(exp_) && memcmp((got), exp_, sizeof(exp_)) == 0); \
    } while (0)

/* ---------- message collector ---------- */

typedef struct {
    uint8_t msgs[16][600];
    size_t lens[16];
    int count;
} collector_t;

static void collect(const uint8_t *msg, size_t len, void *ctx)
{
    collector_t *c = ctx;
    if (c->count < 16 && len <= sizeof(c->msgs[0])) {
        memcpy(c->msgs[c->count], msg, len);
        c->lens[c->count] = len;
    }
    c->count++;
}

/* ---------- packet collector ---------- */

typedef struct {
    uint8_t pkts[64][512];
    size_t lens[64];
    int count;
} packets_t;

static bool collect_pkt(const uint8_t *pkt, size_t len, void *ctx)
{
    packets_t *p = ctx;
    if (p->count < 64) {
        memcpy(p->pkts[p->count], pkt, len);
        p->lens[p->count] = len;
    }
    p->count++;
    return true;
}

/* ---------- midi_stream ---------- */

static void test_stream_channel_and_running_status(void)
{
    collector_t c = {0};
    midi_stream_t s;
    midi_stream_init(&s, collect, &c);
    const uint8_t in[] = {0xB0, 0x07, 0x64, 0x08, 0x10, 0xC2, 0x05, 0x06};
    midi_stream_feed_buf(&s, in, sizeof(in));
    CHECK(c.count == 4);
    CHECK_BYTES(c.msgs[0], c.lens[0], 0xB0, 0x07, 0x64);
    CHECK_BYTES(c.msgs[1], c.lens[1], 0xB0, 0x08, 0x10); /* running status */
    CHECK_BYTES(c.msgs[2], c.lens[2], 0xC2, 0x05);
    CHECK_BYTES(c.msgs[3], c.lens[3], 0xC2, 0x06);
}

static void test_stream_sysex_with_realtime_inside(void)
{
    collector_t c = {0};
    midi_stream_t s;
    midi_stream_init(&s, collect, &c);
    const uint8_t in[] = {0xF0, 0x41, 0x10, 0xF8, 0x12, 0xF7};
    midi_stream_feed_buf(&s, in, sizeof(in));
    CHECK(c.count == 2);
    CHECK_BYTES(c.msgs[0], c.lens[0], 0xF8);
    CHECK_BYTES(c.msgs[1], c.lens[1], 0xF0, 0x41, 0x10, 0x12, 0xF7);
}

static void test_stream_sysex_aborted_by_status(void)
{
    collector_t c = {0};
    midi_stream_t s;
    midi_stream_init(&s, collect, &c);
    const uint8_t in[] = {0xF0, 0x41, 0x10, 0x90, 0x3C, 0x7F};
    midi_stream_feed_buf(&s, in, sizeof(in));
    CHECK(c.count == 1);
    CHECK_BYTES(c.msgs[0], c.lens[0], 0x90, 0x3C, 0x7F);
    CHECK(s.sysex_dropped == 1);
}

static void test_stream_sysex_overflow_dropped(void)
{
    collector_t c = {0};
    midi_stream_t s;
    midi_stream_init(&s, collect, &c);
    midi_stream_feed(&s, 0xF0);
    for (int i = 0; i < MIDI_STREAM_SYSEX_MAX + 10; i++) {
        midi_stream_feed(&s, 0x11);
    }
    midi_stream_feed(&s, 0xF7);
    CHECK(c.count == 0);
    CHECK(s.sysex_dropped == 1);
}

static void test_stream_stray_data(void)
{
    collector_t c = {0};
    midi_stream_t s;
    midi_stream_init(&s, collect, &c);
    midi_stream_feed(&s, 0x10);
    CHECK(c.count == 0);
    CHECK(s.stray_bytes == 1);
}

/* ---------- blemidi encode ---------- */

static void test_timestamp_never_status_like(void)
{
    for (unsigned ts = 0; ts < 0x2000; ts++) {
        uint8_t h, l;
        blemidi_timestamp((uint16_t)ts, &h, &l);
        CHECK((h & 0xC0) == 0x80);
        CHECK(l >= 0x80 && l < 0xF0);
        if (l < 0x80 || l >= 0xF0) {
            break;
        }
    }
}

static void test_encode_cc(void)
{
    packets_t p = {0};
    const uint8_t cc[] = {0xB0, 0x10, 0x7F};
    CHECK(blemidi_encode(cc, sizeof(cc), 0, 20, collect_pkt, &p) == 1);
    CHECK_BYTES(p.pkts[0], p.lens[0], 0x80, 0x80, 0xB0, 0x10, 0x7F);
}

static void test_encode_short_sysex_has_ts_before_f7(void)
{
    /* Editor mode on, the exact frame other projects verified on a KATANA-AIR. */
    uint8_t sx[32];
    size_t n = katana_build_editor_mode(sx, sizeof(sx), KATANA_AIR_MODEL, true);
    packets_t p = {0};
    CHECK(blemidi_encode(sx, n, 0, 20, collect_pkt, &p) == 1);
    CHECK_BYTES(p.pkts[0], p.lens[0], 0x80, 0x80, 0xF0, 0x41, 0x00, 0x00, 0x00, 0x00, 0x50, 0x12, 0x7F,
                0x00, 0x00, 0x01, 0x01, 0x7F, 0x80, 0xF7);
}

static void test_encode_long_sysex_roundtrip(size_t payload_len, size_t max_packet)
{
    uint8_t sx[600];
    sx[0] = 0xF0;
    for (size_t i = 0; i < payload_len; i++) {
        sx[1 + i] = (uint8_t)(i & 0x7F);
    }
    sx[1 + payload_len] = 0xF7;
    size_t len = payload_len + 2;

    packets_t p = {0};
    int n = blemidi_encode(sx, len, 1234, max_packet, collect_pkt, &p);
    CHECK(n > 0 && n == p.count);
    for (int i = 0; i < p.count; i++) {
        CHECK(p.lens[i] <= max_packet);
        CHECK(p.pkts[i][0] & 0x80);
    }
    /* Strict framing: exactly one F7 in total, always preceded by a timestamp byte, and the
     * payload bytes (everything that is not header/timestamp/F0/F7) rebuild the message exactly. */
    int f7_count = 0;
    uint8_t rebuilt[600];
    size_t rn = 0;
    for (int i = 0; i < p.count; i++) {
        for (size_t j = 1; j < p.lens[i]; j++) {
            uint8_t b = p.pkts[i][j];
            if (b == 0xF7 && !(j + 1 < p.lens[i] && (p.pkts[i][j + 1] & 0x80))) {
                f7_count++;
                CHECK(j >= 2 && (p.pkts[i][j - 1] & 0x80) && p.pkts[i][j - 1] != 0xF7);
            }
            if (!(b & 0x80)) {
                rebuilt[rn++] = b;
            }
        }
    }
    CHECK(f7_count == 1);
    CHECK(rn == payload_len && memcmp(rebuilt, sx + 1, payload_len) == 0);

    /* last packet ends with [ts][F7] */
    size_t ll = p.lens[p.count - 1];
    CHECK(p.pkts[p.count - 1][ll - 1] == 0xF7);
    CHECK((p.pkts[p.count - 1][ll - 2] & 0x80) != 0);

    collector_t c = {0};
    blemidi_decoder_t d;
    blemidi_decoder_init(&d, collect, &c);
    for (int i = 0; i < p.count; i++) {
        CHECK(blemidi_decode_packet(&d, p.pkts[i], p.lens[i]));
    }
    CHECK(c.count == 1);
    CHECK(c.lens[0] == len && memcmp(c.msgs[0], sx, len) == 0);
}

static void test_encode_rejects_bad_input(void)
{
    packets_t p = {0};
    const uint8_t no_end[] = {0xF0, 0x41, 0x10};
    const uint8_t hi_bit[] = {0xF0, 0x41, 0x90, 0xF7};
    const uint8_t data_first[] = {0x10, 0x20};
    CHECK(blemidi_encode(no_end, sizeof(no_end), 0, 20, collect_pkt, &p) < 0);
    CHECK(blemidi_encode(hi_bit, sizeof(hi_bit), 0, 20, collect_pkt, &p) < 0);
    CHECK(blemidi_encode(data_first, sizeof(data_first), 0, 20, collect_pkt, &p) < 0);
    const uint8_t cc[] = {0xB0, 0x10, 0x7F};
    CHECK(blemidi_encode(cc, sizeof(cc), 0, 5, collect_pkt, &p) < 0); /* packet too small */
    CHECK(p.count == 0);
}

/* ---------- blemidi decode ---------- */

static void test_decode_multiple_messages_and_running_status(void)
{
    /* [hdr][ts]B0 07 64 [ts]08 10 (running status) [ts]C0 05 */
    const uint8_t pkt[] = {0x80, 0x81, 0xB0, 0x07, 0x64, 0x82, 0x08, 0x10, 0x83, 0xC0, 0x05};
    collector_t c = {0};
    blemidi_decoder_t d;
    blemidi_decoder_init(&d, collect, &c);
    CHECK(blemidi_decode_packet(&d, pkt, sizeof(pkt)));
    CHECK(c.count == 3);
    CHECK_BYTES(c.msgs[0], c.lens[0], 0xB0, 0x07, 0x64);
    CHECK_BYTES(c.msgs[1], c.lens[1], 0xB0, 0x08, 0x10);
    CHECK_BYTES(c.msgs[2], c.lens[2], 0xC0, 0x05);
}

static void test_decode_running_status_without_ts(void)
{
    const uint8_t pkt[] = {0x80, 0x81, 0x90, 0x3C, 0x7F, 0x3E, 0x7F};
    collector_t c = {0};
    blemidi_decoder_t d;
    blemidi_decoder_init(&d, collect, &c);
    blemidi_decode_packet(&d, pkt, sizeof(pkt));
    CHECK(c.count == 2);
    CHECK_BYTES(c.msgs[1], c.lens[1], 0x90, 0x3E, 0x7F);
}

static void test_decode_ts_byte_equal_to_f7(void)
{
    /* timestamp low byte F7 before the real F7 must not end the SysEx early */
    const uint8_t pkt[] = {0x80, 0x81, 0xF0, 0x41, 0x7E, 0xF7, 0xF7};
    collector_t c = {0};
    blemidi_decoder_t d;
    blemidi_decoder_init(&d, collect, &c);
    blemidi_decode_packet(&d, pkt, sizeof(pkt));
    CHECK(c.count == 1);
    CHECK_BYTES(c.msgs[0], c.lens[0], 0xF0, 0x41, 0x7E, 0xF7);
}

static void test_decode_tolerates_missing_ts_before_f7(void)
{
    const uint8_t pkt[] = {0x80, 0x81, 0xF0, 0x41, 0x10, 0xF7};
    collector_t c = {0};
    blemidi_decoder_t d;
    blemidi_decoder_init(&d, collect, &c);
    blemidi_decode_packet(&d, pkt, sizeof(pkt));
    CHECK(c.count == 1);
    CHECK_BYTES(c.msgs[0], c.lens[0], 0xF0, 0x41, 0x10, 0xF7);
}

static void test_decode_realtime_inside_sysex(void)
{
    const uint8_t p1[] = {0x80, 0x81, 0xF0, 0x41, 0x10};
    const uint8_t p2[] = {0x80, 0x22, 0x82, 0xF8, 0x33, 0x83, 0xF7};
    collector_t c = {0};
    blemidi_decoder_t d;
    blemidi_decoder_init(&d, collect, &c);
    blemidi_decode_packet(&d, p1, sizeof(p1));
    blemidi_decode_packet(&d, p2, sizeof(p2));
    CHECK(c.count == 2);
    CHECK_BYTES(c.msgs[0], c.lens[0], 0xF8);
    CHECK_BYTES(c.msgs[1], c.lens[1], 0xF0, 0x41, 0x10, 0x22, 0x33, 0xF7);
}

static void test_decode_rejects_bad_header(void)
{
    const uint8_t pkt[] = {0x10, 0x81, 0xB0, 0x07, 0x64};
    blemidi_decoder_t d;
    collector_t c = {0};
    blemidi_decoder_init(&d, collect, &c);
    CHECK(!blemidi_decode_packet(&d, pkt, sizeof(pkt)));
    CHECK(d.bad_packets == 1);
    CHECK(c.count == 0);
}

/* ---------- Roland SysEx ---------- */

static void test_roland_checksum_known_frames(void)
{
    /* KATANA MkII editor mode frame from TuxKatana docs: ... 7F 00 00 01 01 7F F7 */
    uint8_t out[32];
    const uint8_t on = 1;
    size_t n = roland_build_dt1(out, sizeof(out), 0x00, KATANA_MK2_MODEL, KATANA_ADDR_EDITOR_MODE, &on, 1);
    CHECK_BYTES(out, n, 0xF0, 0x41, 0x00, 0x00, 0x00, 0x00, 0x33, 0x12, 0x7F, 0x00, 0x00, 0x01, 0x01, 0x7F,
                0xF7);

    /* Roland manual example: address 40 00 7F, data 00 -> checksum 41 (3-byte addresses) */
    const uint8_t a[] = {0x40, 0x00, 0x7F, 0x00};
    CHECK(roland_checksum(a, sizeof(a)) == 0x41);
}

static void test_roland_rq1_and_parse(void)
{
    uint8_t out[32];
    size_t n = roland_build_rq1(out, sizeof(out), 0x00, KATANA_AIR_MODEL, KATANA_ADDR_ACTIVE_PATCH, 0x13 * 128);
    /* size 0x980 = 00 00 13 00 in 7-bit form */
    CHECK(n == 18);
    CHECK_BYTES(&out[12], 4, 0x00, 0x00, 0x13, 0x00);

    roland_msg_t m;
    CHECK(roland_parse(out, n, 4, &m));
    CHECK(m.command == ROLAND_CMD_RQ1);
    CHECK(m.model.len == 4 && memcmp(m.model.bytes, KATANA_AIR_MODEL.bytes, 4) == 0);
    CHECK(m.data_len == 4);

    out[n - 2] ^= 0x01; /* corrupt checksum */
    CHECK(!roland_parse(out, n, 4, &m));
}

static void test_roland_select_channel(void)
{
    uint8_t out[32];
    size_t n = katana_build_select_channel(out, sizeof(out), KATANA_AIR_MODEL, 4); /* B1 */
    roland_msg_t m;
    CHECK(roland_parse(out, n, 4, &m));
    CHECK(m.command == ROLAND_CMD_DT1);
    CHECK(m.data_len == 2 && m.data[0] == 0x00 && m.data[1] == 0x04);
    CHECK(katana_build_select_channel(out, sizeof(out), KATANA_AIR_MODEL, 7) == 0);
}

static void test_roland_rejects_8bit(void)
{
    uint8_t out[32];
    const uint8_t bad = 0x80;
    CHECK(roland_build_dt1(out, sizeof(out), 0, KATANA_AIR_MODEL, KATANA_ADDR_AMP_TYPE, &bad, 1) == 0);
    CHECK(roland_build_dt1(out, 4, 0, KATANA_AIR_MODEL, KATANA_ADDR_AMP_TYPE, NULL, 0) == 0);
}

/* Frames copied from a BOSS TONE STUDIO <-> KATANA-AIR EX Bluetooth capture. */
static void test_roland_air_ex_captured_frames(void)
{
    uint8_t out[32];
    size_t n = katana_build_editor_mode(out, sizeof(out), KATANA_AIR_EX_MODEL, true);
    CHECK_BYTES(out, n, 0xF0, 0x41, 0x00, 0x01, 0x05, 0x0C, 0x12, 0x7F, 0x00, 0x00, 0x01, 0x01, 0x7F, 0xF7);

    n = roland_build_rq1(out, sizeof(out), 0x00, KATANA_AIR_EX_MODEL, KATANA_ADDR_CHANNEL, 2);
    CHECK_BYTES(out, n, 0xF0, 0x41, 0x00, 0x01, 0x05, 0x0C, 0x11, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02,
                0x7D, 0xF7);

    /* The amp reports a physical knob turn: DT1 60 00 00 52 = 0x3B */
    const uint8_t knob[] = {0xF0, 0x41, 0x00, 0x01, 0x05, 0x0C, 0x12, 0x60, 0x00, 0x00, 0x52, 0x3B, 0x13, 0xF7};
    roland_msg_t m;
    CHECK(roland_parse(knob, sizeof(knob), 3, &m));
    CHECK(m.device_id == 0x00 && m.command == ROLAND_CMD_DT1);
    CHECK(m.model.len == 3 && memcmp(m.model.bytes, KATANA_AIR_EX_MODEL.bytes, 3) == 0);
    CHECK_BYTES(m.addr.bytes, 4, 0x60, 0x00, 0x00, 0x52);
    CHECK(m.data_len == 1 && m.data[0] == 0x3B);
    CHECK(!roland_parse(knob, sizeof(knob), 4, &m)); /* wrong model length fails the checksum */
}

/* ---------- KATANA parameter map ---------- */

static void test_katana_params_table(void)
{
    for (size_t i = 0; i < katana_param_count; i++) {
        const katana_param_t *p = &katana_params[i];
        CHECK(p->block < KATANA_PATCH_BLOCKS && p->offset < 0x80 && (p->size == 1 || p->size == 2));
        /* no two parameters overlap */
        for (uint8_t k = 0; k < p->size; k++) {
            CHECK(katana_param_at(p->block, (uint8_t)(p->offset + k)) == p);
        }
    }
    CHECK(strcmp(katana_param_at(0x00, 0x52)->name, "preamp_a_gain") == 0);
    CHECK(strcmp(katana_param_at(0x06, 0x18)->name, "reverb_effect_level") == 0);
    CHECK(strcmp(katana_param_at(0x05, 0x63)->name, "delay_delay_time") == 0); /* second byte */
    CHECK(katana_param_at(0x0B, 0x00) == NULL);
    CHECK(katana_param_find("preamp_a_presence") == katana_param_at(0x00, 0x57));
    CHECK(katana_param_find("no_such_param") == NULL);
}

static void test_katana_patch_from_amp(void)
{
    static katana_patch_t patch;
    katana_patch_clear(&patch);
    const katana_param_t *gain = katana_param_at(0x00, 0x52);
    CHECK(katana_patch_value(&patch, gain) == -1);

    /* Knob report captured from a KATANA-AIR EX: DT1 60 00 00 52 = 3B */
    const uint8_t knob[] = {0xF0, 0x41, 0x00, 0x01, 0x05, 0x0C, 0x12, 0x60, 0x00, 0x00, 0x52, 0x3B, 0x13, 0xF7};
    roland_msg_t m;
    CHECK(roland_parse(knob, sizeof(knob), 3, &m));
    CHECK(katana_patch_apply(&patch, m.addr, m.data, m.data_len));
    CHECK(katana_patch_value(&patch, gain) == 0x3B);

    /* A 14-bit value: delay time 2000 ms */
    const uint8_t two[] = {0x0F, 0x50};
    CHECK(katana_patch_apply(&patch, (roland_addr_t){{0x60, 0x00, 0x05, 0x62}}, two, 2));
    CHECK(katana_patch_value(&patch, katana_param_at(0x05, 0x62)) == 2000); /* 0x0F << 7 | 0x50 */

    const char name[] = "KATANA          ";
    CHECK(katana_patch_apply(&patch, (roland_addr_t){{0x60, 0x00, 0x00, 0x00}}, (const uint8_t *)name, 16));
    char out[17];
    katana_patch_name(&patch, out);
    CHECK(strcmp(out, "KATANA") == 0);

    CHECK(!katana_patch_apply(&patch, (roland_addr_t){{0x00, 0x01, 0x00, 0x00}}, two, 2));
}

static void test_roland_addr_add(void)
{
    roland_addr_t a = roland_addr_add((roland_addr_t){{0x60, 0x00, 0x00, 0x7F}}, 1);
    CHECK_BYTES(a.bytes, 4, 0x60, 0x00, 0x01, 0x00);
}

static void test_identity_request(void)
{
    uint8_t out[8];
    size_t n = midi_build_identity_request(out, sizeof(out), 0x7F);
    CHECK_BYTES(out, n, 0xF0, 0x7E, 0x7F, 0x06, 0x01, 0xF7);
}

static void test_status_led_patterns(void)
{
    uint8_t r, g, b;
    /* Off: dark in both halves. */
    status_colour(STATUS_IDLE, true, &r, &g, &b);
    CHECK(r == 0 && g == 0 && b == 0);
    /* Scanning: slow blue blink. */
    status_pattern_t scan = status_pattern(STATUS_SCANNING);
    CHECK(scan.blink && scan.period_ms == 500);
    status_colour(STATUS_SCANNING, true, &r, &g, &b);
    CHECK(r == 0 && g == 0 && b > 0);
    status_colour(STATUS_SCANNING, false, &r, &g, &b);
    CHECK(r == 0 && g == 0 && b == 0);
    /* Connecting: the same blue, clearly faster. */
    status_pattern_t conn = status_pattern(STATUS_CONNECTING);
    CHECK(conn.blink && conn.period_ms * 3 <= scan.period_ms);
    status_colour(STATUS_CONNECTING, true, &r, &g, &b);
    CHECK(r == 0 && g == 0 && b > 0);
    /* Ready: steady green, lit in both halves. */
    CHECK(!status_pattern(STATUS_READY).blink);
    status_colour(STATUS_READY, false, &r, &g, &b);
    CHECK(r == 0 && g > 0 && b == 0);
    /* Error: steady red. */
    CHECK(!status_pattern(STATUS_ERROR).blink);
    status_colour(STATUS_ERROR, false, &r, &g, &b);
    CHECK(r > 0 && g == 0 && b == 0);
    CHECK(STATUS_ERROR_MS == 3000);
}

static void test_status_error_overrides(void)
{
    /* While an error is shown, red wins over every state; afterwards the current state shows. */
    for (int s = STATUS_IDLE; s <= STATUS_ERROR; s++) {
        CHECK(status_shown((status_t)s, true) == STATUS_ERROR);
        CHECK(status_shown((status_t)s, false) == (status_t)s);
    }
    /* Log names the hardware tests match on. */
    CHECK(strcmp(status_name(STATUS_IDLE), "off") == 0);
    CHECK(strcmp(status_name(STATUS_SCANNING), "scanning") == 0);
    CHECK(strcmp(status_name(STATUS_CONNECTING), "connecting") == 0);
    CHECK(strcmp(status_name(STATUS_READY), "ready") == 0);
    CHECK(strcmp(status_name(STATUS_ERROR), "error") == 0);
}

int main(void)
{
    test_stream_channel_and_running_status();
    test_stream_sysex_with_realtime_inside();
    test_stream_sysex_aborted_by_status();
    test_stream_sysex_overflow_dropped();
    test_stream_stray_data();

    test_timestamp_never_status_like();
    test_encode_cc();
    test_encode_short_sysex_has_ts_before_f7();
    for (size_t mp = 6; mp <= 40; mp++) {
        for (size_t len = 0; len <= 130; len++) {
            test_encode_long_sysex_roundtrip(len, mp);
        }
    }
    test_encode_long_sysex_roundtrip(17, 20);  /* exactly one packet boundary */
    test_encode_long_sysex_roundtrip(0, 20);   /* empty SysEx F0 F7 */
    test_encode_rejects_bad_input();

    test_decode_multiple_messages_and_running_status();
    test_decode_running_status_without_ts();
    test_decode_ts_byte_equal_to_f7();
    test_decode_tolerates_missing_ts_before_f7();
    test_decode_realtime_inside_sysex();
    test_decode_rejects_bad_header();

    test_roland_checksum_known_frames();
    test_roland_rq1_and_parse();
    test_roland_select_channel();
    test_roland_rejects_8bit();
    test_roland_air_ex_captured_frames();
    test_katana_params_table();
    test_katana_patch_from_amp();
    test_roland_addr_add();
    test_identity_request();
    test_status_led_patterns();
    test_status_error_overrides();

    printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
