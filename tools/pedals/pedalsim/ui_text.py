"""A text front end: type commands instead of turning knobs. Also runs scripted checks (--script)."""
import time

from .controls import ActionButton, ChannelSwitches, Footswitch, Knob, PageSwitch, TapTempo
from .transports import SimTransport

HELP = """commands:
  show                          every control and what the amp has
  <pedal>.<knob> <value>        turn a knob: 0-127, ms for delay time, or a type name (amp.type Crunch)
  sweep <pedal>.<knob> <a> <b>  turn a knob slowly from a to b (like a hand on a pot)
  <key>                         press the footswitch with that key (b, d, r, m, f, e; 0-6 = channels)
  save                          press Save on the channel switcher
  tap <n> <ms>                  tap the tap-tempo switch n times, ms apart
  amp <parameter> <value>       simulated amp only: turn a knob on the amp itself
  wait <seconds>                let the amp answer
  quit"""


class TextUI:
    def __init__(self, board, out=print):
        self.b, self.out = board, out

    def find(self, ref):
        pname, _, cname = ref.partition(".")
        for p in self.b.pedals:
            if p.name == pname:
                for c in p.controls:
                    if c.label.lower().replace(" ", "").startswith(cname.lower()):
                        return c
        raise ValueError(f"no control {ref!r}")

    def run_for(self, seconds):
        end = time.monotonic() + seconds
        while True:
            self.b.tick(time.monotonic())
            if time.monotonic() >= end:
                return
            time.sleep(0.005)

    def turn(self, knob, value):
        if knob.options and not value.lstrip("-").isdigit():
            idx = next((i for i, o in enumerate(knob.options) if o[0].lower() == value.lower()), None)
            if idx is None:
                raise ValueError(f"types: {', '.join(o[0] for o in knob.options)}")
            pos = idx
        else:
            pos = int(value)
        self.b.output(knob.move(pos, time.monotonic()))

    def command(self, line):
        words = line.split()
        if not words or words[0].startswith("#"):
            return True
        cmd = words[0]
        if cmd in ("quit", "exit", "q"):
            return False
        if cmd == "help":
            self.out(HELP)
        elif cmd == "show":
            self.show()
        elif cmd == "wait":
            self.run_for(float(words[1]))
        elif cmd == "tap":
            n, ms = int(words[1]), int(words[2])
            tap = next((c for p in self.b.pedals for c in p.controls if isinstance(c, TapTempo)), None)
            if tap is None:
                raise ValueError("no delay pedal")
            for i in range(n):
                self.b.output(tap.press(time.monotonic()))
                if i < n - 1:
                    self.run_for(ms / 1000)
        elif cmd == "sweep":
            knob, a, b = self.find(words[1]), int(words[2]), int(words[3])
            step = 1 if b >= a else -1
            for pos in range(a, b + step, step):
                self.b.output(knob.move(pos, time.monotonic()))
                self.run_for(0.004)
        elif cmd == "save":
            btn = next((c for p in self.b.pedals for c in p.controls if isinstance(c, ActionButton)), None)
            if btn is None:
                raise ValueError("no channel switcher")
            self.b.output(btn.press())
        elif cmd == "amp":
            if not isinstance(self.b.t, SimTransport):
                raise ValueError("'amp' works only with --via sim")
            self.b.t.turn_amp_knob(words[1], int(words[2]))
        elif "." in cmd:
            self.turn(self.find(cmd), words[1])
        else:
            self.press(cmd)
        self.run_for(0.05)
        return True

    def press(self, key):
        for p in self.b.pedals:
            for c in p.controls:
                if isinstance(c, ChannelSwitches) and key in c.keys:
                    self.b.output(c.press(c.keys.index(key)))
                    return
                if isinstance(c, (Footswitch, PageSwitch)) and c.key == key:
                    self.b.output(c.press())
                    return
        raise ValueError(f"no switch on key {key!r}; type help")

    def show(self):
        for p in self.b.pedals:
            self.out(f"[{p.title}]")
            for c in p.controls:
                if isinstance(c, Knob):
                    pick = "" if c.is_picked_up() else "   (not picked up: turn past the amp's value)"
                    page = f" {c.page}" if c.page else ""
                    self.out(f"  {c.label + page:<14} knob {self.b.amp_units(c):<12} amp {self.b.amp_units_of(c)}{pick}")
                elif isinstance(c, Footswitch):
                    led = {None: "?", True: "ON", False: "off"}[c.led]
                    self.out(f"  {c.label:<14} [{c.key}] LED {led}")
                elif isinstance(c, PageSwitch):
                    self.out(f"  {c.label:<14} [{c.key}] editing {c.page}")
                elif isinstance(c, ChannelSwitches):
                    lit = c.names[c.active] if c.active is not None else "?"
                    self.out(f"  channels       [0-6] lit: {lit}")

    def loop(self, lines=None):
        self.run_for(0.5)
        if lines is None:
            self.out(HELP)
        src = iter(lines) if lines is not None else None
        while True:
            try:
                line = next(src) if src else input("pedals> ")
            except (StopIteration, EOFError):
                return
            if src:
                self.out(f"pedals> {line.rstrip()}")
            try:
                if not self.command(line):
                    return
            except (ValueError, IndexError) as e:
                self.out(f"  {e}")
