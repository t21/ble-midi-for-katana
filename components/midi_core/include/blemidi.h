/*
 * BLE-MIDI 1.0 packet framing (Apple / MMA "MIDI over Bluetooth LE").
 *
 * Packet: [header 0b10hhhhhh] then for each message [timestamp 0b1lllllll][status][data...]
 * SysEx may span packets: continuation packets carry [header][sysex data...], and
 * the closing F7 is always preceded by its own timestamp byte.
 *
 * The KATANA-AIR is strict about this: a SysEx whose F7 is not preceded by a
 * timestamp byte is silently ignored (confirmed by two independent projects).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "midi_stream.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Standard BLE-MIDI service / characteristic UUIDs (string form). */
#define BLEMIDI_SERVICE_UUID_STR "03B80E5A-EDE8-4B33-A751-6CE34EC4C700"
#define BLEMIDI_CHAR_UUID_STR    "7772E5DB-3868-4112-A1A9-F2669D106BF3"

/* Smallest packet we can frame SysEx into: header, ts, F0, one data byte, ts, F7. */
#define BLEMIDI_MIN_PACKET 6

/* Called once per BLE packet to write (Write Without Response). Return false to abort. */
typedef bool (*blemidi_packet_cb)(const uint8_t *pkt, size_t len, void *ctx);

/*
 * Split a 13-bit millisecond timestamp into header and timestamp bytes.
 * The low byte is kept out of F0..FF so no receiver can mistake it for a
 * SysEx / System Real-Time status byte.
 */
void blemidi_timestamp(uint16_t ts_ms, uint8_t *header, uint8_t *ts_low);

/*
 * Frame one complete MIDI message (channel, system common, real-time or a full
 * F0..F7 SysEx) into one or more BLE packets of at most max_packet bytes
 * (use ATT MTU - 3). Returns the number of packets written, or -1 on error.
 */
int blemidi_encode(const uint8_t *msg, size_t len, uint16_t ts_ms, size_t max_packet,
                   blemidi_packet_cb cb, void *ctx);

/* Decoder: strips headers / timestamps and reassembles messages across packets. */
typedef struct {
    midi_stream_t stream;
    uint32_t bad_packets;
} blemidi_decoder_t;

void blemidi_decoder_init(blemidi_decoder_t *d, midi_stream_msg_cb cb, void *ctx);
void blemidi_decoder_reset(blemidi_decoder_t *d);
/* Feed one GATT notification payload. Returns false if the packet was malformed. */
bool blemidi_decode_packet(blemidi_decoder_t *d, const uint8_t *pkt, size_t len);

#ifdef __cplusplus
}
#endif
