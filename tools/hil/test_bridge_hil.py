"""Hardware-in-the-loop tests through the bridge to the amp.

Through the C6-Zero test peer:      KB_SERIAL=/dev/cu.usbmodem1101 pytest tools/hil -v
Through a USB-MIDI interface + DIN: KB_MIDI_PORT="UM-ONE" pytest tools/hil -v
Skipped when neither is set.
"""
import os
import time

import pytest

import katana_sysex as ks
from midi_transport import MidiParser, open_transport, wait_sysex

SERIAL = os.environ.get("KB_SERIAL")
PORT = os.environ.get("KB_MIDI_PORT")
MODEL = tuple(bytes.fromhex(os.environ.get("KB_MODEL", "01050C")))
needs_rig = pytest.mark.skipif(not (SERIAL or PORT), reason="set KB_SERIAL or KB_MIDI_PORT")


@pytest.fixture(scope="module")
def t():
    tr = open_transport(PORT, SERIAL)
    yield tr
    tr.close()


def drain(t):
    end = time.monotonic() + 0.2
    while time.monotonic() < end:
        t.poll()
        time.sleep(0.01)


def test_parser_offline():
    p = MidiParser()
    msgs = p.feed([0x41, 0xF0, 0x41, 0xF8, 0x10, 0xF7, 0xB0, 0x07, 0x64, 0x08, 0x10])
    assert msgs == [("msg", [0xF8]), ("sysex", [0x41, 0x10]), ("msg", [0xB0, 0x07, 0x64]), ("msg", [0xB0, 0x08, 0x10])]


@needs_rig
def test_identity_reply(t):
    drain(t)
    t.send_sysex(ks.identity_request())
    r = wait_sysex(t, 3, lambda d: d[:1] == [0x7E] and d[2:4] == [0x06, 0x02], echo=None)
    assert r, "no identity reply"
    assert r[4] == ks.ROLAND


@needs_rig
def test_read_current_channel(t):
    t.send_sysex(ks.editor_mode(True, MODEL))
    drain(t)
    t.send_sysex(ks.rq1(ks.ADDR_CHANNEL, 2, MODEL))
    r = wait_sysex(t, 3, lambda d: d[:1] == [ks.ROLAND], echo=None)
    p = ks.parse(r, len(MODEL)) if r else None
    assert p and p["command"] == ks.DT1 and p["addr"] == ks.ADDR_CHANNEL
    assert 0 <= p["data"][1] <= 6


@needs_rig
def test_large_sysex_survives(t):
    """Reading 128 bytes of the active patch exercises multi-packet BLE SysEx both ways."""
    drain(t)
    t.send_sysex(ks.rq1(ks.ADDR_ACTIVE_PATCH, 0x80, MODEL))
    got, end = [], time.monotonic() + 3
    while time.monotonic() < end:
        for kind, data in t.poll():
            if kind == "sysex" and ks.parse(data, len(MODEL)):
                got.append(ks.parse(data, len(MODEL)))
        time.sleep(0.005)
    assert got and sum(len(p["data"]) for p in got) == 0x80
