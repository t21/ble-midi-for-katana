#include "roland_sysex.h"

#include <string.h>

uint8_t roland_checksum(const uint8_t *bytes, size_t len)
{
    uint32_t sum = 0;
    for (size_t i = 0; i < len; i++) {
        sum += bytes[i];
    }
    return (uint8_t)((128 - (sum & 0x7F)) & 0x7F);
}

static size_t build(uint8_t *out, size_t cap, uint8_t device_id, roland_model_t model, uint8_t cmd,
                    roland_addr_t addr, const uint8_t *body, size_t body_len)
{
    if (model.len < 1 || model.len > 4) {
        return 0;
    }
    size_t need = 1 + 1 + 1 + model.len + 1 + 4 + body_len + 1 + 1;
    if (!out || cap < need || device_id > 0x7F) {
        return 0;
    }
    for (size_t i = 0; i < 4; i++) {
        if ((addr.bytes[i] | (i < model.len ? model.bytes[i] : 0)) & 0x80) {
            return 0;
        }
    }
    for (size_t i = 0; i < body_len; i++) {
        if (body[i] & 0x80) {
            return 0;
        }
    }
    size_t n = 0;
    out[n++] = 0xF0;
    out[n++] = ROLAND_MANUFACTURER_ID;
    out[n++] = device_id;
    memcpy(&out[n], model.bytes, model.len);
    n += model.len;
    out[n++] = cmd;
    size_t sum_start = n;
    memcpy(&out[n], addr.bytes, 4);
    n += 4;
    if (body_len) {
        memcpy(&out[n], body, body_len);
        n += body_len;
    }
    out[n] = roland_checksum(&out[sum_start], n - sum_start);
    n++;
    out[n++] = 0xF7;
    return n;
}

size_t roland_build_dt1(uint8_t *out, size_t cap, uint8_t device_id, roland_model_t model,
                        roland_addr_t addr, const uint8_t *data, size_t data_len)
{
    return build(out, cap, device_id, model, ROLAND_CMD_DT1, addr, data, data_len);
}

size_t roland_build_rq1(uint8_t *out, size_t cap, uint8_t device_id, roland_model_t model,
                        roland_addr_t addr, uint32_t size)
{
    if (size >= (1u << 28)) {
        return 0;
    }
    uint8_t sz[4] = {
        (uint8_t)((size >> 21) & 0x7F),
        (uint8_t)((size >> 14) & 0x7F),
        (uint8_t)((size >> 7) & 0x7F),
        (uint8_t)(size & 0x7F),
    };
    return build(out, cap, device_id, model, ROLAND_CMD_RQ1, addr, sz, sizeof(sz));
}

bool roland_parse(const uint8_t *f, size_t len, size_t model_len, roland_msg_t *out)
{
    /* F0 41 dev <model> cmd a a a a [data...] sum F7 */
    if (model_len < 1 || model_len > 4) {
        return false;
    }
    const size_t cmd_pos = 3 + model_len;
    const size_t addr_pos = cmd_pos + 1;
    if (!f || len < addr_pos + 4 + 2 || f[0] != 0xF0 || f[len - 1] != 0xF7 || f[1] != ROLAND_MANUFACTURER_ID) {
        return false;
    }
    for (size_t i = 1; i < len - 1; i++) {
        if (f[i] & 0x80) {
            return false;
        }
    }
    size_t sum_pos = len - 2;
    if (roland_checksum(&f[addr_pos], sum_pos - addr_pos) != f[sum_pos]) {
        return false;
    }
    if (out) {
        out->device_id = f[2];
        memset(&out->model, 0, sizeof(out->model));
        out->model.len = (uint8_t)model_len;
        memcpy(out->model.bytes, &f[3], model_len);
        out->command = f[cmd_pos];
        memcpy(out->addr.bytes, &f[addr_pos], 4);
        out->data = &f[addr_pos + 4];
        out->data_len = sum_pos - (addr_pos + 4);
    }
    return true;
}

size_t midi_build_identity_request(uint8_t *out, size_t cap, uint8_t device_id)
{
    if (!out || cap < 6 || device_id > 0x7F) {
        return 0;
    }
    const uint8_t req[6] = {0xF0, 0x7E, device_id, 0x06, 0x01, 0xF7};
    memcpy(out, req, sizeof(req));
    return sizeof(req);
}

size_t katana_build_editor_mode(uint8_t *out, size_t cap, roland_model_t model, bool on)
{
    uint8_t v = on ? 0x01 : 0x00;
    return roland_build_dt1(out, cap, ROLAND_DEFAULT_DEVICE_ID, model, KATANA_ADDR_EDITOR_MODE, &v, 1);
}

size_t katana_build_select_channel(uint8_t *out, size_t cap, roland_model_t model, uint8_t channel)
{
    if (channel > 6) {
        return 0;
    }
    uint8_t v[2] = {0x00, channel};
    return roland_build_dt1(out, cap, ROLAND_DEFAULT_DEVICE_ID, model, KATANA_ADDR_CHANNEL, v, 2);
}

roland_addr_t roland_addr_add(roland_addr_t base, uint32_t offset)
{
    uint32_t v = ((uint32_t)(base.bytes[0] & 0x7F) << 21) | ((uint32_t)(base.bytes[1] & 0x7F) << 14) |
                 ((uint32_t)(base.bytes[2] & 0x7F) << 7) | (uint32_t)(base.bytes[3] & 0x7F);
    v += offset;
    roland_addr_t r = {{
        (uint8_t)((v >> 21) & 0x7F),
        (uint8_t)((v >> 14) & 0x7F),
        (uint8_t)((v >> 7) & 0x7F),
        (uint8_t)(v & 0x7F),
    }};
    return r;
}
