"""Pedals + bridge mapping + transport: one pedalboard, driven by a UI loop calling tick()."""
from .ccmap import BY_CC, CHANNELS, Mapper, scale_in, show


def fmt(msg):
    if msg[0] & 0xF0 == 0xC0:
        return f"PC {msg[1]} ({CHANNELS[msg[1]] if msg[1] < len(CHANNELS) else '?'})"
    return f"CC {msg[1]} = {msg[2]}"


class Board:
    def __init__(self, pedals, transport, send="dt1", log=print, verbose=False):
        """send="dt1": the mapping runs here (bridge firmware unchanged).
        send="cc": plain CC/PC go to the bridge, for when its mapping layer exists."""
        self.pedals, self.t, self.send, self.log, self.verbose = pedals, transport, send, log, verbose
        ccs = set().union(*(c.midi_ccs() for p in pedals for c in p.controls))
        self.mapper = Mapper(ccs)
        if send == "dt1":
            self.t.read_channel()  # the answer re-reads every watched parameter

    def output(self, msgs):
        for msg in msgs:
            if self.verbose:
                self.log(f"pedal -> {fmt(msg)}")
            if self.send == "cc":
                self.t.send_midi(msg)
                continue
            for action in self.mapper.to_amp(msg):
                if action[0] == "status":
                    self.log(action[1])
                elif action[0] == "raw":
                    self.t.write_raw(action[1], action[2])
                elif action[0] == "channel":
                    self.t.channel(action[1])
                    self._from_amp(("channel", action[1]))  # the amp does not confirm a commanded switch
                else:
                    _, name, value = action
                    self.t.write(name, value)
                    if name in ("fx1_fx_type", "fx2_fx_type"):
                        self.t.read(self.mapper.per_type_watched(name[:3]))

    def amp_units(self, knob):
        """What the knob's position means on the amp, e.g. 'Gain 72' for CC 87."""
        if knob.options or knob.wide:
            return knob.describe()
        row = BY_CC.get(knob.cc)
        return show(row, scale_in(row, knob.pos)) if row else str(knob.pos)

    def amp_units_of(self, knob):
        a = knob.amp_value()
        if a is None:
            return "?"
        if knob.options:
            return knob.options[a][0] if a is not None else "?"
        if knob.wide:
            return str(a)
        row = BY_CC.get(knob.cc)
        return show(row, scale_in(row, a)) if row else str(a)

    def _from_amp(self, ev):
        msgs, reread = self.mapper.from_amp(ev)
        if reread:
            self.t.read(reread)
        for msg in msgs:
            self._to_pedals(msg)

    def _to_pedals(self, msg):
        for p in self.pedals:
            p.on_midi(msg)

    def tick(self, now):
        """Poll the amp, then let the knobs send what the rate limit held back. True if anything changed."""
        changed = False
        for ev in self.t.poll():
            changed = True
            if ev[0] == "reread":
                self.mapper.amp.clear()
                self.t.read(self.mapper.watched())
            elif ev[0] == "status":
                self.log(ev[1])
            elif ev[0] == "midi":
                self._to_pedals(ev[1])
            else:
                if self.verbose:
                    self.log(f"amp -> {ev[1]} = {ev[2]}" if ev[0] == "param" else f"amp -> channel {CHANNELS[ev[1]]}")
                self._from_amp(ev)
        for p in self.pedals:
            self.output(p.tick(now))
        return changed
