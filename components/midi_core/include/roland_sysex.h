/*
 * Roland / BOSS "exclusive" messages (DT1 data set, RQ1 data request) and the
 * KATANA-AIR addresses known so far.
 *
 *   F0 41 <dev> <model x1..4> <cmd> <addr x4> <data or size x4> <checksum> F7
 *
 * The model ID length differs between products, so it is part of roland_model_t.
 *
 * Sources (community reverse engineering, not an official BOSS document):
 *   - BOSS TONE STUDIO <-> KATANA-AIR EX Bluetooth capture (2026-12-20): device 00,
 *     3-byte model 01 05 0C, same addresses as below. Physical knobs send DT1 60 00 xx xx.
 *   - BeFeast/katana-air-studio  (original KATANA-AIR, model 00 00 00 50)
 *   - s4mdf0o1/TuxKatana         (same address scheme on the KATANA MkII, model 00 00 00 33)
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ROLAND_MANUFACTURER_ID 0x41
#define ROLAND_CMD_RQ1 0x11
#define ROLAND_CMD_DT1 0x12
#define ROLAND_DEFAULT_DEVICE_ID 0x00

typedef struct {
    uint8_t len;      /* 1..4 */
    uint8_t bytes[4]; /* first len bytes are used */
} roland_model_t;

typedef struct {
    uint8_t bytes[4];
} roland_addr_t;

/* KATANA-AIR EX: captured from BOSS TONE STUDIO (Identity Reply family 0C 05). */
#define KATANA_AIR_EX_MODEL ((roland_model_t){.len = 3, .bytes = {0x01, 0x05, 0x0C}})
/* KATANA-AIR (original), as reported by katana-air-studio. */
#define KATANA_AIR_MODEL ((roland_model_t){.len = 4, .bytes = {0x00, 0x00, 0x00, 0x50}})
/* KATANA MkII, for reference. */
#define KATANA_MK2_MODEL ((roland_model_t){.len = 4, .bytes = {0x00, 0x00, 0x00, 0x33}})

/* Known KATANA-AIR addresses */
#define KATANA_ADDR_EDITOR_MODE   ((roland_addr_t){{0x7F, 0x00, 0x00, 0x01}}) /* 1 byte: 01 = on */
#define KATANA_ADDR_CHANNEL       ((roland_addr_t){{0x00, 0x01, 0x00, 0x00}}) /* 2 bytes: 00 <0..6> */
#define KATANA_ADDR_SAVE_CHANNEL  ((roland_addr_t){{0x7F, 0x00, 0x01, 0x04}}) /* 2 bytes: 00 <1..6> */
#define KATANA_ADDR_ACTIVE_PATCH  ((roland_addr_t){{0x60, 0x00, 0x00, 0x00}}) /* 0x13 blocks x 128 bytes */
#define KATANA_ADDR_AMP_TYPE      ((roland_addr_t){{0x60, 0x00, 0x00, 0x51}}) /* 1 byte, see docs */

/* 7-bit Roland checksum over address + data (or address + size for RQ1). */
uint8_t roland_checksum(const uint8_t *bytes, size_t len);

/* Build a DT1. Returns frame length, or 0 if out is too small or data is not 7-bit. */
size_t roland_build_dt1(uint8_t *out, size_t cap, uint8_t device_id, roland_model_t model,
                        roland_addr_t addr, const uint8_t *data, size_t data_len);

/* Build an RQ1 for `size` bytes. Returns frame length, or 0 on error. */
size_t roland_build_rq1(uint8_t *out, size_t cap, uint8_t device_id, roland_model_t model,
                        roland_addr_t addr, uint32_t size);

typedef struct {
    uint8_t device_id;
    roland_model_t model;
    uint8_t command;
    roland_addr_t addr;
    const uint8_t *data; /* points into the parsed frame */
    size_t data_len;
} roland_msg_t;

/* Parse and checksum-verify a Roland exclusive frame whose model ID is model_len bytes. */
bool roland_parse(const uint8_t *frame, size_t len, size_t model_len, roland_msg_t *out);

/* Universal Identity Request: F0 7E <dev> 06 01 F7 (dev 7F = all devices). */
size_t midi_build_identity_request(uint8_t *out, size_t cap, uint8_t device_id);

/* Convenience builders for the KATANA-AIR */
size_t katana_build_editor_mode(uint8_t *out, size_t cap, roland_model_t model, bool on);
/* channel: 0 = Panel, 1..3 = A1..A3, 4..6 = B1..B3 */
size_t katana_build_select_channel(uint8_t *out, size_t cap, roland_model_t model, uint8_t channel);

/* Address arithmetic in Roland's 7-bit-per-byte address space. */
roland_addr_t roland_addr_add(roland_addr_t base, uint32_t offset);

#ifdef __cplusplus
}
#endif
