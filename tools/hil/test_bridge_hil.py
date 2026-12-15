"""Hardware-in-the-loop tests. Skipped unless KB_MIDI_PORT names the USB-MIDI interface
wired to the bridge's DIN IN/OUT, and the bridge is connected to an amp (or a test peer).

  KB_MIDI_PORT="UM-ONE" pytest tools/hil -v
"""
import os
import time

import pytest

mido = pytest.importorskip("mido")
import katana_sysex as ks  # noqa: E402

PORT = os.environ.get("KB_MIDI_PORT")
MODEL = tuple(bytes.fromhex(os.environ.get("KB_MODEL", "00000050")))
pytestmark = pytest.mark.skipif(not PORT, reason="set KB_MIDI_PORT to run HIL tests")


@pytest.fixture(scope="module")
def ports():
    out = mido.open_output(next(n for n in mido.get_output_names() if PORT.lower() in n.lower()))
    inp = mido.open_input(next(n for n in mido.get_input_names() if PORT.lower() in n.lower()))
    yield out, inp
    out.close()
    inp.close()


def roundtrip(ports, data, want, timeout=3.0):
    out, inp = ports
    for _ in inp.iter_pending():
        pass
    out.send(mido.Message("sysex", data=data))
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        for m in inp.iter_pending():
            if m.type == "sysex" and want(list(m.data)):
                return list(m.data)
        time.sleep(0.005)
    return None


def test_identity_reply(ports):
    r = roundtrip(ports, ks.identity_request(), lambda d: d[:1] == [0x7E] and d[2:4] == [0x06, 0x02])
    assert r, "no identity reply"
    assert r[4] == ks.ROLAND


def test_read_current_channel(ports):
    roundtrip(ports, ks.editor_mode(True, MODEL), lambda d: False, timeout=0.3)
    r = roundtrip(ports, ks.rq1(ks.ADDR_CHANNEL, 2, MODEL), lambda d: d[:1] == [ks.ROLAND])
    p = ks.parse(r) if r else None
    assert p and p["command"] == ks.DT1 and p["addr"] == ks.ADDR_CHANNEL
    assert 0 <= p["data"][1] <= 6


def test_large_sysex_survives(ports):
    """Reading the whole active patch exercises multi-packet BLE SysEx in both directions."""
    got = []
    out, inp = ports
    out.send(mido.Message("sysex", data=ks.rq1(ks.ADDR_ACTIVE_PATCH, 0x80, MODEL)))
    end = time.monotonic() + 3
    while time.monotonic() < end:
        for m in inp.iter_pending():
            if m.type == "sysex" and ks.parse(m.data):
                got.append(ks.parse(m.data))
        time.sleep(0.005)
    assert got and sum(len(p["data"]) for p in got) == 0x80
