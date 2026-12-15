#include "midi_stream.h"

#include <string.h>

int midi_status_data_len(uint8_t status)
{
    if (status < 0x80) {
        return -1;
    }
    switch (status & 0xF0) {
    case 0x80: /* note off */
    case 0x90: /* note on */
    case 0xA0: /* poly pressure */
    case 0xB0: /* control change */
    case 0xE0: /* pitch bend */
        return 2;
    case 0xC0: /* program change */
    case 0xD0: /* channel pressure */
        return 1;
    default:
        break;
    }
    switch (status) {
    case 0xF1: /* MTC quarter frame */
    case 0xF3: /* song select */
        return 1;
    case 0xF2: /* song position */
        return 2;
    case 0xF6: /* tune request */
        return 0;
    case 0xF0: /* SysEx: variable */
    default:
        return -1;
    }
}

void midi_stream_init(midi_stream_t *s, midi_stream_msg_cb cb, void *ctx)
{
    memset(s, 0, sizeof(*s));
    s->cb = cb;
    s->ctx = ctx;
}

void midi_stream_reset(midi_stream_t *s)
{
    midi_stream_msg_cb cb = s->cb;
    void *ctx = s->ctx;
    uint32_t dropped = s->sysex_dropped;
    uint32_t stray = s->stray_bytes;
    midi_stream_init(s, cb, ctx);
    s->sysex_dropped = dropped;
    s->stray_bytes = stray;
}

static void emit(midi_stream_t *s, const uint8_t *msg, size_t len)
{
    if (s->cb) {
        s->cb(msg, len, s->ctx);
    }
}

static void sysex_abort(midi_stream_t *s)
{
    if (s->in_sysex) {
        s->in_sysex = false;
        s->sysex_len = 0;
        s->sysex_overflow = false;
        s->sysex_dropped++;
    }
}

static void sysex_append(midi_stream_t *s, uint8_t b)
{
    if (s->sysex_len < sizeof(s->sysex)) {
        s->sysex[s->sysex_len++] = b;
    } else {
        s->sysex_overflow = true;
    }
}

void midi_stream_feed(midi_stream_t *s, uint8_t b)
{
    /* System Real-Time: single byte, may appear anywhere, does not disturb state. */
    if (b >= 0xF8) {
        emit(s, &b, 1);
        return;
    }

    if (b == 0xF7) { /* End of SysEx */
        if (s->in_sysex) {
            sysex_append(s, 0xF7);
            if (s->sysex_overflow) {
                s->sysex_dropped++;
            } else {
                emit(s, s->sysex, s->sysex_len);
            }
            s->in_sysex = false;
            s->sysex_len = 0;
            s->sysex_overflow = false;
        } else {
            s->stray_bytes++;
        }
        return;
    }

    if (b == 0xF0) {
        sysex_abort(s);
        s->in_sysex = true;
        s->sysex_len = 0;
        s->sysex_overflow = false;
        sysex_append(s, 0xF0);
        s->running_status = 0;
        return;
    }

    if (b & 0x80) {
        /* Any other status byte ends an unterminated SysEx. */
        sysex_abort(s);
        int n = midi_status_data_len(b);
        if (n == 0) { /* tune request */
            emit(s, &b, 1);
            s->running_status = 0;
            return;
        }
        if (n < 0) { /* undefined F4/F5 */
            s->running_status = 0;
            return;
        }
        /* System Common messages cancel running status but are still assembled. */
        s->running_status = b;
        s->data_needed = (uint8_t)n;
        s->data_count = 0;
        return;
    }

    /* Data byte */
    if (s->in_sysex) {
        sysex_append(s, b);
        return;
    }
    if (s->running_status == 0) {
        s->stray_bytes++;
        return;
    }
    s->data[s->data_count++] = b;
    if (s->data_count >= s->data_needed) {
        uint8_t msg[3] = {s->running_status, s->data[0], s->data[1]};
        emit(s, msg, (size_t)1 + s->data_needed);
        s->data_count = 0;
        if (s->running_status >= 0xF0) {
            s->running_status = 0; /* no running status for System Common */
        }
    }
}

void midi_stream_feed_buf(midi_stream_t *s, const uint8_t *buf, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        midi_stream_feed(s, buf[i]);
    }
}
