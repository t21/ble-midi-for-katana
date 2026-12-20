#include "katana_params.h"

#include <string.h>

static size_t linear(uint8_t block, uint8_t offset)
{
    return ((size_t)block << 7) | (offset & 0x7F);
}

const katana_param_t *katana_param_at(uint8_t block, uint8_t offset)
{
    size_t a = linear(block, offset);
    for (size_t i = 0; i < katana_param_count; i++) {
        size_t start = linear(katana_params[i].block, katana_params[i].offset);
        if (a >= start && a < start + katana_params[i].size) {
            return &katana_params[i];
        }
    }
    return NULL;
}

roland_addr_t katana_param_addr(const katana_param_t *p)
{
    return (roland_addr_t){{0x60, 0x00, p->block, p->offset}};
}

void katana_patch_clear(katana_patch_t *patch)
{
    memset(patch, 0, sizeof(*patch));
}

bool katana_patch_apply(katana_patch_t *patch, roland_addr_t addr, const uint8_t *data, size_t len)
{
    if (addr.bytes[0] != 0x60 || addr.bytes[1] != 0x00) {
        return false;
    }
    size_t start = linear(addr.bytes[2], addr.bytes[3]);
    for (size_t i = 0; i < len && start + i < KATANA_PATCH_SIZE; i++) {
        patch->bytes[start + i] = data[i] & 0x7F;
        patch->known[start + i] = true;
    }
    return start < KATANA_PATCH_SIZE;
}

int katana_patch_value(const katana_patch_t *patch, const katana_param_t *p)
{
    size_t a = linear(p->block, p->offset);
    int v = 0;
    for (size_t i = 0; i < p->size; i++) {
        if (a + i >= KATANA_PATCH_SIZE || !patch->known[a + i]) {
            return -1;
        }
        v = (v << 7) | patch->bytes[a + i];
    }
    return v;
}

void katana_patch_name(const katana_patch_t *patch, char out[17])
{
    for (size_t i = 0; i < 16; i++) {
        uint8_t c = patch->bytes[i];
        out[i] = (patch->known[i] && c >= 0x20 && c < 0x7F) ? (char)c : ' ';
    }
    out[16] = '\0';
    for (int i = 15; i >= 0 && out[i] == ' '; i--) {
        out[i] = '\0';
    }
}

const katana_param_t *katana_param_find(const char *name)
{
    for (size_t i = 0; i < katana_param_count; i++) {
        if (strcmp(katana_params[i].name, name) == 0) {
            return &katana_params[i];
        }
    }
    return NULL;
}
