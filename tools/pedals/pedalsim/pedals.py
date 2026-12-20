"""The pedals of the Pedal plan, as tables. A pedal is knobs, switches and the CCs they send.

Key bindings (in the window): each pedal's footswitches have a key, shown on the switch.
"""
from . import ccmap as m
from .controls import ActionButton, ChannelSwitches, Footswitch, Knob, PageSwitch, TapTempo


class Pedal:
    def __init__(self, name, title, controls, note=""):
        self.name, self.title, self.controls, self.note = name, title, controls, note

    def knobs(self):
        return [c for c in self.controls if isinstance(c, Knob)]

    def on_midi(self, msg):
        return any([c.on_midi(msg) for c in self.controls])

    def tick(self, now):
        out = []
        for k in self.knobs():
            out += k.tick(now)
        return out


def amp(hidden_amps=False):
    types = m.AMP_TYPES_PANEL + (m.AMP_TYPES_HIDDEN if hidden_amps else [])
    return Pedal("amp", "Amp", [
        Knob("Type", 14, options=types),
        Knob("Gain", 15), Knob("Volume", 16), Knob("Bass", 17), Knob("Middle", 18),
        Knob("Treble", 19), Knob("Presence", 20),
        Knob("Chain", 62, options=m.CHAIN_TYPES),
        Footswitch("Bright", 63, key="t"),
    ], "Presence, Chain and Bright are not on the amp's panel. Chain values are not confirmed by ear yet.")


def channel():
    return Pedal("channel", "Channel switcher", [ChannelSwitches(m.CHANNELS), ActionButton("Save", 60)],
                 "Keys 0-6. The lit LED is what the amp reports. Save writes your edits into the lit channel "
                 "(not Panel); it has no key, so it cannot be hit by accident.")


def boost():
    return Pedal("boost", "Boost / drive", [
        Knob("Type", 22, options=m.BOOST_TYPES),
        Knob("Drive", 23), Knob("Tone", 24), Knob("Bottom", 25), Knob("Level", 26), Knob("Direct mix", 61),
        Knob("Solo level", 90),
        Footswitch("On", 21, key="b"),
        Footswitch("Solo", 3, key="s"),
    ], "Direct mix blends the clean signal back in. Solo adds Solo level on top, for leads.")


def delay():
    time = Knob("Time ms", 29, wide=(1, 2000))
    return Pedal("delay", "Delay", [
        Knob("Type", 28, options=m.DELAY_TYPES),
        time, Knob("Feedback", 31), Knob("Level", 85),
        Footswitch("On", 27, key="d"),
        TapTempo("Tap", time, key="space"),
    ], "Tap with the space bar.")


def reverb():
    return Pedal("reverb", "Reverb", [
        Knob("Type", 87, options=m.REVERB_TYPES),
        Knob("Time", 88), Knob("Level", 89),
        Footswitch("On", 86, key="r"),
    ])


def modfx():
    shared = [
        Knob("Type", {"MOD": 103, "FX": 105}, options=m.MOD_TYPES),
        Knob("Rate", {"MOD": 106, "FX": 109}),
        Knob("Depth", {"MOD": 107, "FX": 110}),
        Knob("Level", {"MOD": 108, "FX": 111}),
    ]
    return Pedal("modfx", "MOD / FX", shared + [
        PageSwitch("Edit", ["MOD", "FX"], shared, key="e"),
        Footswitch("MOD on", 102, key="m"),
        Footswitch("FX on", 104, key="f"),
    ], "The knobs edit the block chosen with Edit.")


def eq():
    return Pedal("eq", "EQ", [
        Knob("Low", 113), Knob("Low-mid", 114), Knob("High-mid", 115), Knob("High", 116), Knob("Level", 117),
        Footswitch("On", 112, key="q"),
    ], "The amp's 4-band EQ, only in BOSS TONE STUDIO. Centre = 0 dB.")


def gate():
    return Pedal("gate", "Noise gate", [
        Knob("Threshold", 119), Knob("Release", 9),
        Footswitch("On", 118, key="g"),
    ])


def volume():
    return Pedal("volume", "Volume (expression)", [Knob("Volume", 7)],
                 "A treadle for the channel volume.")


ALL = {"amp": amp, "channel": channel, "boost": boost, "delay": delay, "reverb": reverb, "eq": eq, "gate": gate,
       "volume": volume, "modfx": modfx}
