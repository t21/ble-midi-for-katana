#include "katana_params.h"

#include <string.h>

#define P1(n, b, o) {(n), (b), (o), 1}
#define P2(n, b, o) {(n), (b), (o), 2}

const katana_param_t katana_params[] = {
    /* Amp (preamp) */
    P1("amp.on", 0x00, 0x50),
    P1("amp.type", 0x00, 0x51),
    P1("amp.gain", 0x00, 0x52),
    P1("amp.t_comp", 0x00, 0x53),
    P1("amp.bass", 0x00, 0x54),
    P1("amp.middle", 0x00, 0x55),
    P1("amp.treble", 0x00, 0x56),
    P1("amp.presence", 0x00, 0x57),
    P1("amp.volume", 0x00, 0x58),
    P1("amp.bright", 0x00, 0x59),
    P1("amp.gain_sw", 0x00, 0x5A),
    P1("amp.solo_sw", 0x00, 0x5B),
    P1("amp.solo_level", 0x00, 0x5C),
    /* Booster */
    P1("booster.on", 0x00, 0x30),
    P1("booster.type", 0x00, 0x31),
    P1("booster.drive", 0x00, 0x32),
    P1("booster.bottom", 0x00, 0x33),
    P1("booster.tone", 0x00, 0x34),
    P1("booster.solo_sw", 0x00, 0x35),
    P1("booster.solo_level", 0x00, 0x36),
    P1("booster.level", 0x00, 0x37),
    P1("booster.direct_mix", 0x00, 0x38),
    /* EQ */
    P1("eq.on", 0x01, 0x30),
    P1("eq.low_cut", 0x01, 0x31),
    P1("eq.low_gain", 0x01, 0x32),
    P1("eq.low_mid_freq", 0x01, 0x33),
    P1("eq.low_mid_q", 0x01, 0x34),
    P1("eq.low_mid_gain", 0x01, 0x35),
    P1("eq.high_mid_freq", 0x01, 0x36),
    P1("eq.high_mid_q", 0x01, 0x37),
    P1("eq.high_mid_gain", 0x01, 0x38),
    P1("eq.high_gain", 0x01, 0x39),
    P1("eq.high_cut", 0x01, 0x3A),
    P1("eq.level", 0x01, 0x3B),
    /* Mod and FX */
    P1("mod.on", 0x01, 0x40),
    P1("mod.type", 0x01, 0x41),
    P1("fx.on", 0x03, 0x4C),
    P1("fx.type", 0x03, 0x4D),
    /* Delay */
    P1("delay.on", 0x05, 0x60),
    P1("delay.type", 0x05, 0x61),
    P2("delay.time_ms", 0x05, 0x62),
    P1("delay.feedback", 0x05, 0x64),
    P1("delay.high_cut", 0x05, 0x65),
    P1("delay.level", 0x05, 0x66),
    P1("delay.direct_mix", 0x05, 0x67),
    /* Reverb */
    P1("reverb.on", 0x06, 0x10),
    P1("reverb.type", 0x06, 0x11),
    P1("reverb.time", 0x06, 0x12),
    P2("reverb.pre_delay_ms", 0x06, 0x13),
    P1("reverb.low_cut", 0x06, 0x15),
    P1("reverb.high_cut", 0x06, 0x16),
    P1("reverb.density", 0x06, 0x17),
    P1("reverb.level", 0x06, 0x18),
    P1("reverb.direct_mix", 0x06, 0x19),
    P1("reverb.spring_sens", 0x06, 0x1A),
    /* Noise suppressor */
    P1("ns.on", 0x06, 0x63),
    P1("ns.threshold", 0x06, 0x64),
    P1("ns.release", 0x06, 0x65),
    /* Delay 2 */
    P1("delay2.on", 0x10, 0x4E),
    P1("delay2.type", 0x10, 0x4F),
    P2("delay2.time_ms", 0x10, 0x50),
    P1("delay2.feedback", 0x10, 0x52),
    P1("delay2.high_cut", 0x10, 0x53),
    P1("delay2.level", 0x10, 0x54),
    P1("delay2.direct_mix", 0x10, 0x55),
    /* Chain and the colour (green/red/yellow) slots of each knob */
    P1("chain.position", 0x12, 0x00),
    P1("booster.green_type", 0x12, 0x01),
    P1("booster.red_type", 0x12, 0x02),
    P1("booster.yellow_type", 0x12, 0x03),
    P1("mod.green_type", 0x12, 0x04),
    P1("mod.red_type", 0x12, 0x05),
    P1("mod.yellow_type", 0x12, 0x06),
    P1("delay.green_type", 0x12, 0x07),
    P1("delay.red_type", 0x12, 0x08),
    P1("delay.yellow_type", 0x12, 0x09),
    P1("fx.green_type", 0x12, 0x0A),
    P1("fx.red_type", 0x12, 0x0B),
    P1("fx.yellow_type", 0x12, 0x0C),
    P1("reverb.green_type", 0x12, 0x0D),
    P1("reverb.red_type", 0x12, 0x0E),
    P1("reverb.yellow_type", 0x12, 0x0F),
    P1("booster.color", 0x12, 0x10),
    P1("mod.color", 0x12, 0x11),
    P1("delay.color", 0x12, 0x12),
    P1("fx.color", 0x12, 0x13),
    P1("reverb.color", 0x12, 0x14),
    P1("eq.post_amp", 0x12, 0x18),
};

const size_t katana_param_count = sizeof(katana_params) / sizeof(katana_params[0]);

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
