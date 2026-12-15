/*
 * Roland / BOSS "exclusive" messages (DT1 data set, RQ1 data request) and the
 * KATANA-AIR addresses known so far.
 *
 *   F0 41 <dev> <model x4> <cmd> <addr x4> <data or size x4> <checksum> F7
 *
 * Sources (community reverse engineering, not an official BOSS document):
 *   - BeFeast/katana-air-studio  (model ID 00 00 00 50, editor mode, channel select,
 *                                 active patch 60 00 xx xx, verified on a KATANA-AIR)
 *   - s4mdf0o1/TuxKatana         (same address scheme on the KATANA MkII, model 00 00 00 33)
 * The KATANA-AIR EX model ID is not confirmed yet: read it from the Identity Reply.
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
    uint8_t bytes[4];
} roland_model_t;

typedef struct {
    uint8_t bytes[4];
} roland_addr_t;

/* KATANA-AIR (original). Verified by others via Identity Reply. */
#define KATANA_AIR_MODEL ((roland_model_t){{0x00, 0x00, 0x00, 0x50}})
/* KATANA MkII, for reference. */
#define KATANA_MK2_MODEL ((roland_model_t){{0x00, 0x00, 0x00, 0x33}})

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

/* Parse and checksum-verify a Roland exclusive frame (4-byte model ID). */
bool roland_parse(const uint8_t *frame, size_t len, roland_msg_t *out);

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
