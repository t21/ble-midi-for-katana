/*
 * KATANA patch parameters: names and addresses in the active patch (60 00 <block> <offset>).
 *
 * The table (katana_params.c) is generated from the community Katana map in
 * docs/data/katana-tsl-map-1.0.0.csv (katana-dev/docs, CC-BY-SA-4.0); names are the ones
 * BOSS TONE STUDIO uses in liveset files. Confirmed on a KATANA-AIR EX so far:
 * preamp_a_gain (00 52), reverb_effect_level (06 18).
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
    bool mk1;       /* supported by the original Katana MkI, per the community map */
} katana_param_t;

/* Parameter by exact name, or NULL. */
const katana_param_t *katana_param_find(const char *name);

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
