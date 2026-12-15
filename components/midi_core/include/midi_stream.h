/*
 * midi_stream: turns a raw MIDI byte stream (5-pin DIN UART, or BLE-MIDI after
 * timestamps are stripped) into complete MIDI messages.
 *
 * Handles running status, System Real-Time bytes interleaved anywhere
 * (including inside SysEx), and SysEx of up to MIDI_STREAM_SYSEX_MAX bytes.
 * Pure C, no ESP-IDF dependency, so it is unit tested on the host.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef MIDI_STREAM_SYSEX_MAX
#define MIDI_STREAM_SYSEX_MAX 512
#endif

/* Called once per complete message. For SysEx, msg starts with F0 and ends with F7. */
typedef void (*midi_stream_msg_cb)(const uint8_t *msg, size_t len, void *ctx);

typedef struct {
    midi_stream_msg_cb cb;
    void *ctx;

    uint8_t running_status; /* 0 when none */
    uint8_t data[2];
    uint8_t data_count;
    uint8_t data_needed;

    bool in_sysex;
    size_t sysex_len;
    bool sysex_overflow;
    uint8_t sysex[MIDI_STREAM_SYSEX_MAX];

    /* Diagnostics */
    uint32_t sysex_dropped;  /* overflowed or aborted SysEx messages */
    uint32_t stray_bytes;    /* data bytes with no status to attach to */
} midi_stream_t;

void midi_stream_init(midi_stream_t *s, midi_stream_msg_cb cb, void *ctx);
void midi_stream_reset(midi_stream_t *s);
void midi_stream_feed(midi_stream_t *s, uint8_t byte);
void midi_stream_feed_buf(midi_stream_t *s, const uint8_t *buf, size_t len);

static inline bool midi_stream_in_sysex(const midi_stream_t *s) { return s->in_sysex; }

/* Number of data bytes that follow a channel/system-common status byte (-1: SysEx/unknown). */
int midi_status_data_len(uint8_t status);

#ifdef __cplusplus
}
#endif
