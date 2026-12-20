/*
 * KATANA-AIR patch parameters: names and addresses in the active patch (60 00 <block> <offset>).
 *
 * Source: the original KATANA-AIR map in BeFeast/katana-air-studio (crates/katana-air-ble/src/params.rs).
 * Confirmed on a KATANA-AIR EX so far: preamp.gain (00 52), reverb.level (06 18).
 * The rest is being checked against the AIR EX (pedal plan, step 1).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "roland_sysex.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KATANA_PATCH_BLOCKS 0x13
#define KATANA_PATCH_BLOCK_SIZE 128
#define KATANA_PATCH_SIZE (KATANA_PATCH_BLOCKS * KATANA_PATCH_BLOCK_SIZE)

typedef struct {
    const char *name;
    uint8_t block;  /* third address byte */
    uint8_t offset; /* fourth address byte */
    uint8_t size;   /* 1, or 2 for 14-bit values sent MSB first, 7 bits per byte */
} katana_param_t;

extern const katana_param_t katana_params[];
extern const size_t katana_param_count;

/* The parameter that covers 60 00 <block> <offset> (also the second byte of a 2-byte one), or NULL. */
const katana_param_t *katana_param_at(uint8_t block, uint8_t offset);

/* Address of a parameter in the active patch. */
roland_addr_t katana_param_addr(const katana_param_t *p);

/* A copy of the active patch, filled from the amp's DT1 messages. */
typedef struct {
    uint8_t bytes[KATANA_PATCH_SIZE];
    bool known[KATANA_PATCH_SIZE];
} katana_patch_t;

void katana_patch_clear(katana_patch_t *patch);

/* Store a DT1 addressed to 60 00 xx xx. Returns false for other addresses. */
bool katana_patch_apply(katana_patch_t *patch, roland_addr_t addr, const uint8_t *data, size_t len);

/* Value of a parameter, or -1 if not received yet. */
int katana_patch_value(const katana_patch_t *patch, const katana_param_t *p);

/* Patch name (16 characters at 60 00 00 00), NUL terminated, trailing spaces removed. */
void katana_patch_name(const katana_patch_t *patch, char out[17]);

#ifdef __cplusplus
}
#endif
