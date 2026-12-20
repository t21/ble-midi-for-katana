"""Pedal controls, written the way the pedal firmware will work, so the behaviour can be tried first.

All of them talk MIDI: they produce CC/PC messages (bytes) and learn the amp's state from the
CC/PC messages the bridge sends back (on_midi). Time is passed in, so tests can drive it.
"""

PICKUP_WINDOW = 1  # a knob within this many steps of the amp's value counts as picked up


class Knob:
    """A pot. Sends a CC when moved, at most every `interval` seconds, with pickup.

    Pickup: after a channel change (or a change on the amp itself) the knob sends nothing until it
    reaches the amp's current value, so the sound never jumps. `pickup=False` sends right away.

    cc may be an int, or a dict {page: cc} for knobs shared between blocks (MOD/FX pedal).
    wide=(lo, hi) makes a 14-bit knob that sends MSB on cc and LSB on cc+1 (delay time in ms).
    """

    def __init__(self, label, cc, options=None, wide=None, interval=0.015, pickup=True):
        self.label = label
        self.ccs = cc if isinstance(cc, dict) else {None: cc}
        self.page = next(iter(self.ccs))
        self.options = options  # [(label, value)] for a rotary switch: position i sends value
        self.wide = wide
        self.interval = interval
        self.pickup = pickup and not options  # a rotary switch has no pickup: it always sends its position
        self.amp = {}  # cc -> amp value in knob units (None = unknown)
        self.pos = self.lo
        self.picked = {}
        self.pending = None
        self.last_send = -1e9

    # knob units: CC value 0-127, an option index, or the 14-bit value (ms)
    @property
    def lo(self):
        return self.wide[0] if self.wide else 0

    @property
    def hi(self):
        if self.options:
            return len(self.options) - 1
        return self.wide[1] if self.wide else 127

    @property
    def cc(self):
        return self.ccs[self.page]

    def midi_ccs(self):
        ccs = set(self.ccs.values())
        return ccs | {c + 1 for c in ccs} if self.wide else ccs

    def amp_value(self):
        return self.amp.get(self.cc)

    def is_picked_up(self):
        return not self.pickup or self.picked.get(self.cc, self.amp_value() is None)

    def set_page(self, page):
        self.page = page
        a = self.amp_value()
        if a is not None:
            if self.options:
                self.pos = a
            else:
                self.picked[self.cc] = abs(self.pos - a) <= self._window()

    def move(self, pos, now):
        """The player turned the knob to pos. Returns messages to send now (maybe none)."""
        pos = max(self.lo, min(self.hi, int(pos)))
        prev, self.pos = self.pos, pos
        if not self.is_picked_up():
            a = self.amp_value()
            if not (min(prev, pos) <= a <= max(prev, pos) or abs(pos - a) <= self._window()):
                return []
            self.picked[self.cc] = True
        self.pending = pos
        return self.tick(now)

    def _window(self):
        return PICKUP_WINDOW * (16 if self.wide else 1)

    def tick(self, now):
        if self.pending is None or now - self.last_send < self.interval:
            return []
        value, self.pending, self.last_send = self.pending, None, now
        self.amp[self.cc] = value
        return self._messages(value)

    def _messages(self, value):
        if self.options:
            return [bytes([0xB0, self.cc, self.options[value][1]])]
        if self.wide:
            return [bytes([0xB0, self.cc, (value >> 7) & 0x7F]), bytes([0xB0, self.cc + 1, value & 0x7F])]
        return [bytes([0xB0, self.cc, value])]

    def on_midi(self, msg):
        """A report from the amp. Returns True when the knob's display should change."""
        if msg[0] & 0xF0 != 0xB0:
            return False
        cc, v = msg[1], msg[2]
        for c in self.ccs.values():
            if self.options and cc == c:
                idx = next((i for i, o in enumerate(self.options) if o[1] == v), None)
                self.amp[c] = idx
                if idx is not None and c == self.cc:
                    self.pos = idx  # a rotary switch shows what the amp has (like an LED ring)
                return True
            if self.wide and cc in (c, c + 1):
                old = self.amp.get(c) or 0
                new = (v << 7) | (old & 0x7F) if cc == c else (old & ~0x7F) | v
                self._learn(c, new)
                return True
            if not self.wide and not self.options and cc == c:
                self._learn(c, v)
                return True
        return False

    def _learn(self, c, value):
        if self.amp.get(c) == value:
            return
        self.amp[c] = value
        if self.pending is None:
            self.picked[c] = abs(self.pos - value) <= self._window() if c == self.cc else False

    def describe(self):
        if self.options:
            return self.options[self.pos][0]
        return str(self.pos)


class Footswitch:
    """A latching footswitch with an LED. The LED shows the amp's state, not the switch's guess."""

    def __init__(self, label, cc, key=None):
        self.label, self.cc, self.key = label, cc, key
        self.led = None  # None = unknown

    def midi_ccs(self):
        return {self.cc}

    def press(self, now=0):
        self.led = not self.led
        return [bytes([0xB0, self.cc, 127 if self.led else 0])]

    def on_midi(self, msg):
        if msg[0] & 0xF0 == 0xB0 and msg[1] == self.cc:
            self.led = msg[2] >= 64
            return True
        return False


class PageSwitch:
    """Chooses which block shared knobs edit (MOD or FX), like the amp's shared BST/MOD knob."""

    def __init__(self, label, pages, knobs, key=None):
        self.label, self.pages, self.knobs, self.key = label, pages, knobs, key
        self.page = pages[0]

    def press(self, now=0):
        self.page = self.pages[(self.pages.index(self.page) + 1) % len(self.pages)]
        for k in self.knobs:
            k.set_page(self.page)
        return []

    def on_midi(self, msg):
        return False

    def midi_ccs(self):
        return set()


class ChannelSwitches:
    """Seven switches, one per channel, each sends a Program Change. The lit LED follows the amp."""

    def __init__(self, names, keys=None):
        self.names = names
        self.keys = keys or [str(i) for i in range(len(names))]
        self.active = None

    def midi_ccs(self):
        return set()

    def press(self, i, now=0):
        return [bytes([0xC0, i])]

    def on_midi(self, msg):
        if msg[0] & 0xF0 == 0xC0 and msg[1] < len(self.names):
            self.active = msg[1]
            return True
        return False


class TapTempo:
    """Tap the switch in time; the delay time becomes the average gap of the last taps.

    A gap longer than `max_ms` starts over. Sets the time knob, so the knob and the amp agree.
    """

    def __init__(self, label, knob, key="space", taps=4, max_ms=2000):
        self.label, self.knob, self.key, self.taps, self.max_ms = label, knob, key, taps, max_ms
        self.times = []

    def press(self, now):
        if self.times and (now - self.times[-1]) * 1000 > self.max_ms:
            self.times = []
        self.times = (self.times + [now])[-self.taps:]
        if len(self.times) < 2:
            return []
        gaps = [b - a for a, b in zip(self.times, self.times[1:])]
        ms = round(sum(gaps) / len(gaps) * 1000)
        self.knob.picked[self.knob.cc] = True  # tapping is a deliberate new value: no pickup
        self.knob.last_send = -1e9
        return self.knob.move(ms, now)

    def on_midi(self, msg):
        return False

    def midi_ccs(self):
        return set()


class ActionButton:
    """A momentary button that sends CC <cc> = 127 once, e.g. Save. It has no LED and no key on purpose."""

    def __init__(self, label, cc, key=None):
        self.label, self.cc, self.key = label, cc, key

    def press(self, now=0):
        return [bytes([0xB0, self.cc, 127])]

    def on_midi(self, msg):
        return False

    def midi_ccs(self):
        return set()
