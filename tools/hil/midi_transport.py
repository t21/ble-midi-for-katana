"""Two ways for the Mac to reach the bridge's DIN side:

  MidoPort    a USB-MIDI interface wired to the DIN jacks (mido / python-rtmidi)
  SerialPeer  the C6-Zero test peer (test_peer/), raw MIDI bytes over its USB serial port

Both offer send_sysex(body) and poll() -> list of messages, where a message is
("sysex", [body bytes without F0/F7]) or ("msg", [status, data...]).
"""
import time


class MidiParser:
    """Byte stream -> messages. Running status, real-time inside SysEx, SysEx up to max_sysex."""

    LEN = {0x80: 2, 0x90: 2, 0xA0: 2, 0xB0: 2, 0xE0: 2, 0xC0: 1, 0xD0: 1}
    SYS = {0xF1: 1, 0xF2: 2, 0xF3: 1, 0xF6: 0}

    def __init__(self, max_sysex=4096):
        self.max_sysex = max_sysex
        self.sysex = None
        self.status = 0
        self.need = 0
        self.data = []

    def feed(self, chunk):
        out = []
        for b in chunk:
            if b >= 0xF8:
                out.append(("msg", [b]))
            elif b == 0xF0:
                self.sysex, self.status = [], 0
            elif b == 0xF7:
                if self.sysex is not None:
                    out.append(("sysex", self.sysex))
                self.sysex = None
            elif b & 0x80:
                self.sysex = None
                n = self.LEN.get(b & 0xF0, self.SYS.get(b))
                if n == 0:
                    out.append(("msg", [b]))
                    self.status = 0
                elif n is None:
                    self.status = 0
                else:
                    self.status, self.need, self.data = b, n, []
            elif self.sysex is not None:
                if len(self.sysex) < self.max_sysex:
                    self.sysex.append(b)
            elif self.status:
                self.data.append(b)
                if len(self.data) == self.need:
                    out.append(("msg", [self.status] + self.data))
                    self.data = []
                    if self.status >= 0xF0:
                        self.status = 0
        return out


class SerialPeer:
    def __init__(self, port):
        import serial  # pyserial

        self.ser = serial.Serial(port, 115200, timeout=0)
        time.sleep(0.1)
        self.ser.reset_input_buffer()  # drop any boot text
        self.parser = MidiParser()

    def send_sysex(self, body):
        self.ser.write(bytes([0xF0, *body, 0xF7]))

    def send_raw(self, data):
        self.ser.write(bytes(data))

    def poll(self):
        chunk = self.ser.read(4096)
        return self.parser.feed(chunk) if chunk else []

    def close(self):
        self.ser.close()


class MidoPort:
    def __init__(self, name):
        import mido

        self.mido = mido
        out = next((n for n in mido.get_output_names() if name.lower() in n.lower()), None)
        inp = next((n for n in mido.get_input_names() if name.lower() in n.lower()), None)
        if not out or not inp:
            raise SystemExit(f"no MIDI port matching {name!r}; have {mido.get_output_names()}")
        self.out = mido.open_output(out)
        self.inp = mido.open_input(inp)

    def send_sysex(self, body):
        self.out.send(self.mido.Message("sysex", data=body))

    def send_raw(self, data):
        self.out.send(self.mido.Message.from_bytes(list(data)))

    def poll(self):
        res = []
        for m in self.inp.iter_pending():
            if m.type == "sysex":
                res.append(("sysex", list(m.data)))
            else:
                res.append(("msg", m.bytes()))
        return res

    def close(self):
        self.out.close()
        self.inp.close()


def open_transport(port=None, serial=None):
    if serial:
        return SerialPeer(serial)
    if port:
        return MidoPort(port)
    raise SystemExit("give --port <USB-MIDI interface> or --serial <C6-Zero serial port>")


def wait_sysex(t, timeout, want=lambda body: True, echo=print):
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        for kind, data in t.poll():
            if kind == "sysex" and want(data):
                return data
            if echo:
                echo("  rx", kind, " ".join(f"{b:02X}" for b in data))
        time.sleep(0.005)
    return None
