"""How parameter writes reach the amp while the bridge has no CC mapping yet.

  console   the N8's serial console (its CH343 port): `write <address> <bytes>`, `get <name>`,
            `channel <n>`; amp reports are read from the bridge log. Needs only the N8.
  peer      the C6-Zero test peer: raw MIDI into the bridge's DIN IN, DT1/RQ1 SysEx passed through.
  midi      a USB-MIDI interface wired to the bridge's DIN jacks, same messages as peer.
  sim       no hardware: a simulated amp with seven channels, for trying the pedals offline.

All give the same calls: write(name, value), channel(n), read(names), send_midi(msg), poll() -> events.
Events: ("param", name, value), ("channel", n), ("reread",), ("midi", bytes), ("status", text).
"""
import queue
import random
import re
import sys
import threading
import time
from pathlib import Path

from . import params
from .ccmap import CHANNELS

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "hil"))
import katana_sysex as ks  # noqa: E402

ANSI = re.compile(r"\x1b\[[0-9;]*[A-Za-z]")
RE_CHANNEL = re.compile(r"amp: channel = (\w+)")
RE_LOG = re.compile(r"amp: ([a-z0-9_]+) = (\d+)")
RE_GET = re.compile(r"^([a-z0-9_]+)\s+60 00 [0-9A-F]{2} [0-9A-F]{2}\s+= (\d+)")


def parse_console_line(line):
    line = ANSI.sub("", line).strip()
    if line.startswith("katana>"):
        line = line[len("katana>"):].strip()
    m = RE_CHANNEL.search(line)
    if m and m.group(1) in CHANNELS:
        return ("channel", CHANNELS.index(m.group(1)))
    m = RE_LOG.search(line) or RE_GET.match(line)
    if m and m.group(1) in params.PARAMS:
        return ("param", m.group(1), int(m.group(2)))
    if "blocks received" in line:
        return ("reread",)
    if "amp connection lost" in line or "not connected to the amp" in line:
        return ("status", "bridge: amp not connected")
    if "amp connected" in line:
        return ("status", "bridge: amp connected")
    return None


class ConsoleTransport:
    def __init__(self, port, log=print):
        import serial

        self.log = log
        self.s = serial.Serial()
        self.s.port, self.s.baudrate, self.s.timeout = port, 115200, 0.05
        self.s.dtr = self.s.rts = False  # do not reset the N8 when opening
        self.s.open()
        self.events = queue.Queue()
        self.cmds = queue.Queue()
        self.waiting = None  # parameter name a 'get' is waiting for
        self.answered = threading.Event()
        self.queued = set()  # names with a 'get' still in the queue
        self.alive = True
        threading.Thread(target=self._reader, daemon=True).start()
        threading.Thread(target=self._writer, daemon=True).start()

    def _reader(self):
        buf = b""
        while self.alive:
            try:
                buf += self.s.read(4096)
            except Exception as e:  # unplugged
                self.events.put(("status", f"serial port error: {e}"))
                return
            *lines, buf = buf.split(b"\n")
            for raw in lines:
                ev = parse_console_line(raw.decode(errors="replace"))
                if ev is None:
                    continue
                if ev[0] == "param" and ev[1] == self.waiting:
                    self.answered.set()
                if ev[0] == "status" and "not connected" in ev[1]:
                    self.answered.set()
                self.events.put(ev)

    def _writer(self):
        while self.alive:
            cmd = self.cmds.get()
            if cmd is None:
                return
            if cmd.startswith("get "):
                # one read at a time: the console is busy until the amp answers
                self.waiting = cmd[4:]
                self.queued.discard(self.waiting)
                self.answered.clear()
                self.s.write(f"{cmd}\r\n".encode())
                self.answered.wait(1.0)
                self.waiting = None
            else:
                self.s.write(f"{cmd}\r\n".encode())
                time.sleep(0.005)

    def write(self, name, value):
        p = params.get(name)
        data = " ".join(f"{b:02X}" for b in p.encode(value))
        self.cmds.put(f"write {''.join(f'{b:02X}' for b in p.addr)} {data}")

    def write_raw(self, addr, data):
        self.cmds.put(f"write {''.join(f'{b:02X}' for b in addr)} {' '.join(f'{b:02X}' for b in data)}")

    def channel(self, n):
        self.cmds.put(f"channel {n}")

    def read_channel(self):
        self.cmds.put("read 00010000 2")  # the answer is logged as 'amp: channel = ...'

    def read(self, names):
        for n in names:
            if n not in self.queued:
                self.queued.add(n)
                self.cmds.put(f"get {n}")

    def send_midi(self, msg):
        raise SystemExit("the console cannot send plain MIDI; use --via peer or --via midi with --send cc")

    def poll(self):
        out = []
        while not self.events.empty():
            out.append(self.events.get())
        return out

    def close(self):
        self.alive = False
        self.cmds.put(None)
        self.s.close()


class WireTransport:
    """DT1/RQ1 SysEx (or plain CC/PC) into the bridge's DIN IN, through the test peer or a USB-MIDI interface."""

    def __init__(self, wire, model=ks.DEFAULT_MODEL, log=print):
        self.t, self.model, self.log = wire, model, log
        self.reads = []
        self.next_read = 0.0

    def write(self, name, value):
        p = params.get(name)
        self.t.send_sysex(ks.dt1(p.addr, p.encode(value), self.model))

    def write_raw(self, addr, data):
        self.t.send_sysex(ks.dt1(addr, data, self.model))

    def channel(self, n):
        self.t.send_sysex(ks.select_channel(n, self.model))

    def read_channel(self):
        self.t.send_sysex(ks.rq1(ks.ADDR_CHANNEL, 2, self.model))

    def read(self, names):
        self.reads += [n for n in names if n not in self.reads]

    def send_midi(self, msg):
        self.t.send_raw(msg)

    def poll(self):
        now = time.monotonic()
        if self.reads and now >= self.next_read:  # pace the requests: one every 20 ms
            p = params.get(self.reads.pop(0))
            self.t.send_sysex(ks.rq1(p.addr, p.size, self.model))
            self.next_read = now + 0.02
        out = []
        for kind, data in self.t.poll():
            if kind != "sysex":
                out.append(("midi", bytes(data)))
                continue
            r = ks.parse(data, len(self.model))
            if not r or r["command"] != ks.DT1:
                continue
            if r["addr"] == ks.ADDR_CHANNEL and len(r["data"]) == 2:
                out.append(("channel", r["data"][1]))
            else:
                out += [("param", n, v) for n, v in params.decode_dt1(r["addr"], r["data"])]
        return out

    def close(self):
        self.t.close()


class SimTransport:
    """A pretend amp: seven channels with their own settings. Writes change the current channel."""

    def __init__(self, log=print, seed=1):
        rnd = random.Random(seed)
        self.log = log
        self.chan = 1
        self.store = [{} for _ in CHANNELS]
        for i, ch in enumerate(self.store):
            for name, p in params.PARAMS.items():
                ch[name] = rnd.randint(1, 2000) if p.size == 2 else rnd.randint(0, 100)
            ch.update(preamp_a_type=[1, 8, 11, 24, 23][i % 5], od_ds_type=i * 3, delay_type=i, reverb_type=i % 7,
                      fx1_fx_type=[29, 19, 20, 21, 26, 23, 22][i], chain_ptn=i % 3, fx2_fx_type=[21, 29, 19, 20, 22, 24, 26][i])
            for n in ("od_ds_on_off", "delay_on_off", "reverb_on_off", "fx1_on_off", "fx2_on_off", "eq_on_off",
                      "ns1_on_off", "od_ds_solo_sw", "preamp_a_bright"):
                ch[n] = rnd.randint(0, 1)
            for n in ("eq_low_gain", "eq_low_mid_gain", "eq_high_mid_gain", "eq_high_gain", "eq_level"):
                ch[n] = rnd.randint(10, 30)
        self.events = []
        self.writes = []

    def read_channel(self):
        self.events.append(("channel", self.chan))

    def write(self, name, value):
        self.store[self.chan][name] = value
        self.writes.append((name, value))
        self.log(f"amp <- {name} = {value}")

    def write_raw(self, addr, data):
        self.writes.append((addr, data))
        self.log(f"amp <- {' '.join(f'{b:02X}' for b in addr)} = {' '.join(f'{b:02X}' for b in data)}")

    def channel(self, n):
        self.chan = n
        self.log(f"amp <- channel {CHANNELS[n]}")  # like the real amp: no report of a commanded switch

    def read(self, names):
        self.events += [("param", n, self.store[self.chan][n]) for n in names]

    def turn_amp_knob(self, name, value):
        """Someone turned a knob on the amp itself: the amp reports it."""
        self.store[self.chan][name] = value
        self.events.append(("param", name, value))

    def send_midi(self, msg):
        raise SystemExit("the simulated amp only takes parameter writes")

    def poll(self):
        out, self.events = self.events, []
        return out

    def close(self):
        pass


def open_transport(via, port=None, model="ex", log=print):
    mdl = ks.KATANA_AIR_EX_MODEL if model == "ex" else ks.KATANA_AIR_MODEL
    if via == "sim":
        return SimTransport(log)
    if not port:
        raise SystemExit(f"--via {via} needs --port (see: make ports)")
    if via == "console":
        return ConsoleTransport(port, log)
    from midi_transport import MidoPort, SerialPeer

    return WireTransport(SerialPeer(port) if via == "peer" else MidoPort(port), mdl, log)
