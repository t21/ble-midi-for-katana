#include "blemidi.h"

#include <string.h>

void blemidi_timestamp(uint16_t ts_ms, uint8_t *header, uint8_t *ts_low)
{
    uint16_t ts = ts_ms & 0x1FFF;
    uint8_t lo = (uint8_t)(0x80 | (ts & 0x7F));
    if (lo >= 0xF0) {
        lo -= 0x10; /* never look like F0..FF; costs at most 16 ms of timestamp accuracy */
    }
    *header = (uint8_t)(0x80 | ((ts >> 7) & 0x3F));
    *ts_low = lo;
}

static int encode_sysex(const uint8_t *msg, size_t len, uint8_t hdr, uint8_t ts, size_t max_packet,
                        blemidi_packet_cb cb, void *ctx)
{
    uint8_t pkt[512];
    if (max_packet > sizeof(pkt)) {
        max_packet = sizeof(pkt);
    }
    const uint8_t *payload = msg + 1;
    size_t plen = len - 2; /* bytes between F0 and F7 */
    int packets = 0;
    size_t n = 0;

    /* Single packet: [hdr][ts][F0][payload][ts][F7] */
    if (plen + 5 <= max_packet) {
        pkt[n++] = hdr;
        pkt[n++] = ts;
        pkt[n++] = 0xF0;
        memcpy(&pkt[n], payload, plen);
        n += plen;
        pkt[n++] = ts;
        pkt[n++] = 0xF7;
        return cb(pkt, n, ctx) ? 1 : -1;
    }

    /* First packet: [hdr][ts][F0][payload...] (never past the payload: the F7 needs its own timestamp) */
    size_t first = max_packet - 3;
    if (first > plen) {
        first = plen;
    }
    pkt[0] = hdr;
    pkt[1] = ts;
    pkt[2] = 0xF0;
    memcpy(&pkt[3], payload, first);
    if (!cb(pkt, 3 + first, ctx)) {
        return -1;
    }
    packets++;

    size_t off = first;
    while (off < plen) {
        size_t remaining = plen - off;
        n = 0;
        pkt[n++] = hdr;
        if (remaining + 3 <= max_packet) {
            /* Last packet: [hdr][payload...][ts][F7] */
            memcpy(&pkt[n], payload + off, remaining);
            n += remaining;
            pkt[n++] = ts;
            pkt[n++] = 0xF7;
            off = plen;
            if (!cb(pkt, n, ctx)) {
                return -1;
            }
            return packets + 1;
        }
        /* Continuation packet: [hdr][payload...] */
        size_t chunk = max_packet - 1;
        if (chunk > remaining) {
            chunk = remaining;
        }
        memcpy(&pkt[n], payload + off, chunk);
        n += chunk;
        off += chunk;
        if (!cb(pkt, n, ctx)) {
            return -1;
        }
        packets++;
    }

    /* Payload ended exactly on a packet boundary: close with [hdr][ts][F7]. */
    pkt[0] = hdr;
    pkt[1] = ts;
    pkt[2] = 0xF7;
    if (!cb(pkt, 3, ctx)) {
        return -1;
    }
    return packets + 1;
}

int blemidi_encode(const uint8_t *msg, size_t len, uint16_t ts_ms, size_t max_packet,
                   blemidi_packet_cb cb, void *ctx)
{
    if (!msg || len == 0 || !cb || max_packet < BLEMIDI_MIN_PACKET || !(msg[0] & 0x80)) {
        return -1;
    }
    uint8_t hdr, ts;
    blemidi_timestamp(ts_ms, &hdr, &ts);

    if (msg[0] == 0xF0) {
        if (len < 2 || msg[len - 1] != 0xF7) {
            return -1;
        }
        for (size_t i = 1; i + 1 < len; i++) {
            if (msg[i] & 0x80) {
                return -1; /* SysEx payload must be 7-bit */
            }
        }
        return encode_sysex(msg, len, hdr, ts, max_packet, cb, ctx);
    }

    if (len > 3) {
        return -1;
    }
    uint8_t pkt[5] = {hdr, ts};
    memcpy(&pkt[2], msg, len);
    return cb(pkt, len + 2, ctx) ? 1 : -1;
}

void blemidi_decoder_init(blemidi_decoder_t *d, midi_stream_msg_cb cb, void *ctx)
{
    midi_stream_init(&d->stream, cb, ctx);
    d->bad_packets = 0;
}

void blemidi_decoder_reset(blemidi_decoder_t *d)
{
    midi_stream_reset(&d->stream);
}

/*
 * Every MIDI status byte in a BLE-MIDI packet is preceded by a timestamp byte,
 * so after the header a byte with bit 7 set is a timestamp, and if the next
 * byte also has bit 7 set, that one is the status. A timestamp followed by a
 * data byte means running status. Inside SysEx, 7-bit bytes are payload.
 * Tolerance: an F7 inside SysEx that is not preceded by a timestamp still ends it.
 */
bool blemidi_decode_packet(blemidi_decoder_t *d, const uint8_t *pkt, size_t len)
{
    if (!pkt || len < 2 || !(pkt[0] & 0x80)) {
        d->bad_packets++;
        return false;
    }
    midi_stream_t *s = &d->stream;
    size_t i = 1;
    while (i < len) {
        uint8_t b = pkt[i];
        if (!(b & 0x80)) {
            midi_stream_feed(s, b); /* SysEx payload or running-status data */
            i++;
            continue;
        }
        /* b has bit 7 set */
        if (i + 1 < len && (pkt[i + 1] & 0x80)) {
            midi_stream_feed(s, pkt[i + 1]); /* b = timestamp, next = status */
            i += 2;
            continue;
        }
        if (b == 0xF7 && midi_stream_in_sysex(s)) {
            midi_stream_feed(s, 0xF7); /* non-conforming sender: F7 without timestamp */
        }
        /* Otherwise b is a timestamp before running-status data (or a trailing timestamp). */
        i++;
    }
    return true;
}
