"""The MIDI map pedals use, and the translation the bridge will do (CC/PC <-> KATANA parameter).

This file is the spec for the bridge's mapping layer: the C table should end up with the same rows.
Pedals send on MIDI channel 1. Kinds of rows:

  range   CC 0-127 scaled to 0..max (and back for the amp's reports)
  switch  CC 64-127 = on, 0-63 = off; reports go out as 127 / 0
  enum    CC value is the type number itself (0..max), no scaling
  msb/lsb a 14-bit value in two CCs (MSB first); the bridge writes when the LSB arrives
  save    CC 127 = write the edited patch into the current channel (A1-B3); Panel cannot be saved
  per-type  rate/depth/level of the MOD or FX block: the parameter depends on the block's current type
"""
from dataclasses import dataclass

from . import params

# ---- type lists (numbers from BeFeast/katana-air-studio params.rs, checked against the 2026-12-20 sweep) ----

AMP_TYPES_PANEL = [("Acoustic", 1), ("Clean", 8), ("Crunch", 11), ("Lead", 24), ("Brown", 23)]
AMP_TYPES_HIDDEN = [
    ("Natural Clean", 0), ("Combo Crunch", 2), ("Stack Crunch", 3), ("HiGain Stack", 4), ("Power Drive", 5),
    ("Extreme Lead", 6), ("Core Metal", 7), ("Clean Twin", 9), ("Pro Crunch", 10), ("Deluxe Crunch", 12),
    ("VO Drive", 13), ("VO Lead", 14), ("Match Drive", 15), ("BG Lead", 16), ("BG Drive", 17),
    ("MS 1959 I", 18), ("MS 1959 I+II", 19), ("R Fier Vintage", 20), ("R Fier Modern", 21), ("T Amp Lead", 22),
    ("Custom Amp", 25),
]
BOOST_TYPES = [
    ("Mid Boost", 0), ("Clean Boost", 1), ("Treble Boost", 2), ("Crunch OD", 3), ("Natural OD", 4),
    ("Warm OD", 5), ("Fat DS", 6), ("Lead DS", 7), ("Metal DS", 8), ("Oct Fuzz", 9), ("Blues Drive", 10),
    ("Overdrive", 11), ("T Scream", 12), ("Turbo OD", 13), ("Distortion", 14), ("Fat Rat", 15), ("Guv DS", 16),
    ("Distortion Plus", 17), ("Metal Zone", 18), ("60s Fuzz", 19), ("Muff Fuzz", 20), ("Custom OD", 21),
]
DELAY_TYPES = [
    ("Digital", 0), ("Pan", 1), ("Stereo", 2), ("Dual Series", 3), ("Dual Parallel", 4), ("Dual L/R", 5),
    ("Reverse", 6), ("Analog", 7), ("Tape Echo", 8), ("Modulate", 9), ("SDE-3000", 10),
]
REVERB_TYPES = [("Ambience", 0), ("Room", 1), ("Hall 1", 2), ("Hall 2", 3), ("Plate", 4), ("Spring", 5),
                ("Modulate", 6)]
# MOD/FX types that have a rate and a depth. The block holds every type's settings at once, so a rate knob
# writes the parameter of whichever type is active: {type: (rate, depth, level)}, names without fx1_/fx2_.
MOD_TYPE_PARAMS = {
    19: ("phaser_rate", "phaser_depth", "phaser_effect_level"),
    20: ("flanger_rate", "flanger_depth", "flanger_effect_level"),
    21: ("tremolo_rate", "tremolo_depth", "tremolo_level"),
    22: ("rotary_rate_fast", "rotary_depth", "rotary_level"),
    23: ("uni_v_rate", "uni_v_depth", "uni_v_level"),
    24: ("pan_rate", "pan_depth", "pan_level"),
    26: ("vibrato_rate", "vibrato_depth", "vibrato_level"),
    29: ("2x2_chorus_low_rate", "2x2_chorus_low_depth", "2x2_chorus_low_level"),
}
MOD_TYPES = [("Chorus", 29), ("Phaser", 19), ("Flanger", 20), ("Tremolo", 21), ("Vibrato", 26),
             ("Uni-V", 23), ("Rotary", 22), ("Pan", 24)]
# Chorus has a low and a high band; the knobs set both.
MOD_TYPE_ALSO = {"2x2_chorus_low_rate": "2x2_chorus_high_rate", "2x2_chorus_low_depth": "2x2_chorus_high_depth",
                 "2x2_chorus_low_level": "2x2_chorus_high_level"}

# Effect order (BOSS TONE STUDIO "CHAIN 1-3"). Which value is which chain is not confirmed on the AIR EX yet.
CHAIN_TYPES = [("1: Amp first", 0), ("2: BST/MOD > Amp", 1), ("3: BST/MOD > DLY/FX > Amp", 2)]

# "Write" in BOSS TONE STUDIO: DT1 7F 00 01 04 = 00 <channel>. From snhirsch/katana-midi-bridge
# doc/katana_sysex.txt (Katana MkI); same channel numbers as the channel select. Not yet tried on the AIR EX.
ADDR_SAVE = (0x7F, 0x00, 0x01, 0x04)

CHANNELS = ["Panel", "A1", "A2", "A3", "B1", "B2", "B3"]


@dataclass(frozen=True)
class Row:
    cc: int
    kind: str  # range | switch | enum | msb | lsb | per-type | save
    param: str  # parameter name; for per-type: "<block>:<slot>", e.g. "fx1:rate"
    max: int = 127
    label: str = ""
    zero: int = None  # shown as dB around this value (EQ: 20 = 0 dB)


ROWS = [
    # Amp pedal
    Row(14, "enum", "preamp_a_type", 25, "Amp type"),
    Row(15, "range", "preamp_a_gain", 120, "Gain"),
    Row(16, "range", "preamp_a_level", 100, "Volume"),
    Row(17, "range", "preamp_a_bass", 100, "Bass"),
    Row(18, "range", "preamp_a_middle", 100, "Middle"),
    Row(19, "range", "preamp_a_treble", 100, "Treble"),
    Row(20, "range", "preamp_a_presence", 100, "Presence"),
    Row(7, "range", "patch_level", 100, "Channel volume (expression)"),
    Row(62, "enum", "chain_ptn", 31, "Effect chain order"),
    # Boost / drive
    Row(21, "switch", "od_ds_on_off", 1, "Booster on"),
    Row(22, "enum", "od_ds_type", 21, "Booster type"),
    Row(23, "range", "od_ds_drive", 120, "Drive"),
    Row(24, "range", "od_ds_tone", 100, "Tone"),
    Row(25, "range", "od_ds_bottom", 100, "Bottom"),
    Row(26, "range", "od_ds_effect_level", 100, "Booster level"),
    Row(61, "range", "od_ds_direct_mix", 100, "Booster direct mix (clean blend)"),
    # Delay
    Row(27, "switch", "delay_on_off", 1, "Delay on"),
    Row(28, "enum", "delay_type", 10, "Delay type"),
    Row(29, "msb", "delay_delay_time", 2000, "Delay time (ms, MSB)"),
    Row(30, "lsb", "delay_delay_time", 2000, "Delay time (ms, LSB)"),
    Row(31, "range", "delay_f_back", 100, "Feedback"),
    Row(85, "range", "delay_effect_level", 120, "Delay level"),
    # Reverb
    Row(86, "switch", "reverb_on_off", 1, "Reverb on"),
    Row(87, "enum", "reverb_type", 6, "Reverb type"),
    Row(88, "range", "reverb_time", 99, "Reverb time"),
    Row(89, "range", "reverb_effect_level", 100, "Reverb level"),
    # MOD / FX
    Row(102, "switch", "fx1_on_off", 1, "MOD on"),
    Row(103, "enum", "fx1_fx_type", 38, "MOD type"),
    Row(104, "switch", "fx2_on_off", 1, "FX on"),
    Row(105, "enum", "fx2_fx_type", 38, "FX type"),
    Row(106, "per-type", "fx1:0", 100, "MOD rate"),
    Row(107, "per-type", "fx1:1", 100, "MOD depth"),
    Row(108, "per-type", "fx1:2", 100, "MOD level"),
    Row(109, "per-type", "fx2:0", 100, "FX rate"),
    Row(110, "per-type", "fx2:1", 100, "FX depth"),
    Row(111, "per-type", "fx2:2", 100, "FX level"),
    # EQ (the amp's own 4-band EQ block; gains 0-40, 20 = 0 dB)
    Row(112, "switch", "eq_on_off", 1, "EQ on"),
    Row(113, "range", "eq_low_gain", 40, "EQ low", 20),
    Row(114, "range", "eq_low_mid_gain", 40, "EQ low-mid", 20),
    Row(115, "range", "eq_high_mid_gain", 40, "EQ high-mid", 20),
    Row(116, "range", "eq_high_gain", 40, "EQ high", 20),
    Row(117, "range", "eq_level", 40, "EQ level", 20),
    # Noise gate
    Row(118, "switch", "ns1_on_off", 1, "Noise gate on"),
    Row(119, "range", "ns1_threshold", 100, "Gate threshold"),
    Row(9, "range", "ns1_release", 100, "Gate release"),
    # Channel switcher: save the edits into the current channel
    Row(60, "save", "", 1, "Save to current channel"),
    # Booster solo and the amp's bright switch
    Row(3, "switch", "od_ds_solo_sw", 1, "Solo on"),
    Row(90, "range", "od_ds_solo_level", 100, "Solo level"),
    Row(63, "switch", "preamp_a_bright", 1, "Bright"),
]
BY_CC = {r.cc: r for r in ROWS}


def scale_in(row, cc_value):
    if row.kind == "switch":
        return 1 if cc_value >= 64 else 0
    if row.kind == "enum":
        return min(cc_value, row.max)
    return round(cc_value * row.max / 127)


def scale_out(row, value):
    if row.kind == "switch":
        return 127 if value else 0
    if row.kind == "enum":
        return min(value, 127)
    return max(0, min(127, round(value * 127 / row.max)))


def show(row, value):
    """A parameter value as the player reads it."""
    return f"{value - row.zero:+d} dB" if row.zero is not None else str(value)


def per_type_name(block, slot, type_value):
    names = MOD_TYPE_PARAMS.get(type_value)
    return f"{block}_{names[slot]}" if names else None


class Mapper:
    """CC/PC from pedals -> parameter writes, and the amp's reports -> CC/PC for pedals.

    Keeps the last value it knows for every parameter (filled from the amp's reports) so that
    it can resolve per-type knobs and drop writes of a value the amp already has.
    """

    def __init__(self, ccs=None):
        self.ccs = ccs  # CCs the pedals in use send: only their parameters are read from the amp
        self.amp = {}  # parameter name -> value
        self.channel = None
        self.msb = {}  # param -> pending MSB

    # -- pedal -> amp ---------------------------------------------------------------------------
    def to_amp(self, msg):
        """msg is MIDI bytes. Returns [("param", name, value) | ("channel", n)]."""
        status = msg[0] & 0xF0
        if status == 0xC0 and msg[1] < len(CHANNELS):
            return [("channel", msg[1])]
        if status != 0xB0 or msg[1] not in BY_CC:
            return []
        row, v = BY_CC[msg[1]], msg[2]
        if row.kind == "save":
            if v < 64:
                return []
            if not self.channel:  # None (unknown) or 0 (Panel)
                return [("status", "save: Panel cannot be saved; select A1-B3 first")]
            return [("raw", ADDR_SAVE, [0x00, self.channel]),
                    ("status", f"saved the edits into {CHANNELS[self.channel]}")]
        if row.kind == "msb":
            self.msb[row.param] = v
            return []
        if row.kind == "lsb":
            value = max(1, min(row.max, (self.msb.get(row.param, 0) << 7) | v))
            return self._write(row.param, value)
        if row.kind == "per-type":
            block, slot = row.param.split(":")
            name = per_type_name(block, int(slot), self.amp.get(f"{block}_fx_type"))
            if name is None:
                return []
            value = scale_in(row, v)
            out = self._write(name, value)
            also = MOD_TYPE_ALSO.get(name[4:])
            if also:
                out += self._write(f"{block}_{also}", value)
            return out
        return self._write(row.param, scale_in(row, v))

    def _write(self, name, value):
        if self.amp.get(name) == value:
            return []  # the amp has it already: no write, no loop
        self.amp[name] = value
        return [("param", name, value)]

    # -- amp -> pedals --------------------------------------------------------------------------
    def from_amp(self, event):
        """event: ("param", name, value) or ("channel", n). Returns (midi messages, names to re-read)."""
        if event[0] == "channel":
            self.channel = event[1]
            self.amp.clear()  # the new channel's values arrive with the re-read
            self.msb.clear()
            return [bytes([0xC0, event[1]])], self.watched()
        _, name, value = event
        self.amp[name] = value
        msgs, reread = [], []
        for row in ROWS:
            if row.kind == "per-type":
                block, slot = row.param.split(":")
                if per_type_name(block, int(slot), self.amp.get(f"{block}_fx_type")) == name:
                    msgs.append(bytes([0xB0, row.cc, scale_out(row, value)]))
            elif row.param == name:
                if row.kind == "msb":
                    msgs.append(bytes([0xB0, row.cc, (value >> 7) & 0x7F]))
                elif row.kind == "lsb":
                    msgs.append(bytes([0xB0, row.cc, value & 0x7F]))
                else:
                    msgs.append(bytes([0xB0, row.cc, scale_out(row, value)]))
        if name in ("fx1_fx_type", "fx2_fx_type"):
            reread = self.per_type_watched(name[:3])
        return msgs, reread

    def per_type_watched(self, block):
        if self.ccs is not None and not any(BY_CC[c].param.startswith(block + ":") for c in self.ccs if c in BY_CC):
            return []
        out = []
        for slot in range(3):
            n = per_type_name(block, slot, self.amp.get(f"{block}_fx_type"))
            if n:
                out.append(n)
        return out

    def watched(self):
        """Parameters the pedals follow: read on start and after each channel change."""
        names = []
        for row in ROWS:
            if self.ccs is not None and row.cc not in self.ccs:
                continue
            if row.kind not in ("per-type", "save") and row.param not in names:
                names.append(row.param)
        return names + self.per_type_watched("fx1") + self.per_type_watched("fx2")

    def check(self):
        """Every mapped parameter exists in the KATANA map."""
        names = [r.param for r in ROWS if r.kind not in ("per-type", "save")]
        for slots in MOD_TYPE_PARAMS.values():
            for s in slots:
                names += [f"fx1_{s}", f"fx2_{s}"]
        names += [f"fx{b}_{s}" for s in MOD_TYPE_ALSO.values() for b in (1, 2)]
        for n in names:
            params.get(n)
        return names
