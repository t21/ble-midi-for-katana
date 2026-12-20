"""Offline tests for the pedal prototypes (no hardware): pytest tools/pedals"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from pedalsim import ccmap, params  # noqa: E402
from pedalsim import pedals as P  # noqa: E402
from pedalsim.board import Board  # noqa: E402
from pedalsim.controls import Knob, TapTempo  # noqa: E402
from pedalsim.transports import SimTransport, WireTransport, parse_console_line  # noqa: E402

import katana_sysex as ks  # noqa: E402  (tools/hil, put on the path by transports)


def cc(n, v):
    return bytes([0xB0, n, v])


def test_every_mapped_parameter_exists():
    assert len(ccmap.Mapper().check()) > 30


def test_no_cc_used_twice_and_all_free_numbers():
    ccs = [r.cc for r in ccmap.ROWS]
    assert len(ccs) == len(set(ccs))
    assert not set(ccs) & {0, 1, 32, 64, 65, 66, 67, 120, 121, 122, 123}  # bank select, mod wheel, sustain...


def test_param_addresses_and_14bit():
    gain = params.get("preamp_a_gain")
    assert gain.addr == (0x60, 0, 0x00, 0x52) and gain.encode(59) == [59]
    t = params.get("delay_delay_time")
    assert t.addr == (0x60, 0, 0x05, 0x62) and t.encode(500) == [3, 116]
    assert params.decode_dt1((0x60, 0, 0x05, 0x62), [3, 116]) == [("delay_delay_time", 500)]
    # a reply covering several parameters is split into each
    assert params.decode_dt1((0x60, 0, 0x00, 0x52), [10, 20, 30]) == [
        ("preamp_a_gain", 10), ("preamp_a_t_comp", 20), ("preamp_a_bass", 30)]


def test_scaling_round_trips():
    gain = ccmap.BY_CC[15]
    assert ccmap.scale_in(gain, 0) == 0 and ccmap.scale_in(gain, 127) == 120
    for v in range(121):
        assert ccmap.scale_in(gain, ccmap.scale_out(gain, v)) == v
    sw = ccmap.BY_CC[21]
    assert ccmap.scale_in(sw, 63) == 0 and ccmap.scale_in(sw, 64) == 1 and ccmap.scale_out(sw, 1) == 127


def test_mapper_writes_and_drops_repeats():
    m = ccmap.Mapper()
    assert m.to_amp(cc(15, 127)) == [("param", "preamp_a_gain", 120)]
    assert m.to_amp(cc(15, 127)) == []  # the amp has it already
    assert m.to_amp(bytes([0xC0, 4])) == [("channel", 4)]
    assert m.to_amp(cc(1, 10)) == []  # not mapped


def test_mapper_delay_time_writes_on_lsb():
    m = ccmap.Mapper()
    assert m.to_amp(cc(29, 3)) == []
    assert m.to_amp(cc(30, 116)) == [("param", "delay_delay_time", 500)]
    msgs, _ = m.from_amp(("param", "delay_delay_time", 1234))
    assert msgs == [cc(29, 1234 >> 7), cc(30, 1234 & 0x7F)]


def test_mapper_per_type_knobs():
    m = ccmap.Mapper()
    assert m.to_amp(cc(106, 64)) == []  # MOD type unknown: nowhere to write
    _, reread = m.from_amp(("param", "fx1_fx_type", 21))
    assert reread == ["fx1_tremolo_rate", "fx1_tremolo_depth", "fx1_tremolo_level"]
    assert m.to_amp(cc(106, 127)) == [("param", "fx1_tremolo_rate", 100)]
    msgs, _ = m.from_amp(("param", "fx1_tremolo_depth", 100))
    assert msgs == [cc(107, 127)]
    assert m.from_amp(("param", "fx1_phaser_depth", 100))[0] == []  # not the active type
    m.from_amp(("param", "fx2_fx_type", 29))  # chorus: both bands
    assert m.to_amp(cc(109, 127)) == [("param", "fx2_2x2_chorus_low_rate", 100),
                                      ("param", "fx2_2x2_chorus_high_rate", 100)]


def test_mapper_channel_report_rereads_and_forgets():
    m = ccmap.Mapper({15})
    m.to_amp(cc(15, 127))
    msgs, reread = m.from_amp(("channel", 2))
    assert msgs == [bytes([0xC0, 2])] and reread == ["preamp_a_gain"]
    assert m.to_amp(cc(15, 127)) == [("param", "preamp_a_gain", 120)]  # sent again on the new channel


def test_knob_pickup():
    k = Knob("Gain", 15, interval=0)
    assert k.move(10, 0) == [cc(15, 10)]  # amp value unknown: sends
    k.on_midi(cc(15, 80))  # channel change: the amp has 80
    assert not k.is_picked_up()
    assert k.move(40, 1) == [] and k.move(70, 2) == []
    assert k.move(85, 3) == [cc(15, 85)]  # passed 80: picked up
    assert k.move(60, 4) == [cc(15, 60)]


def test_knob_rate_limit():
    k = Knob("Gain", 15, interval=0.015, pickup=False)
    assert k.move(1, 0.000) == [cc(15, 1)]
    assert k.move(2, 0.005) == [] and k.move(3, 0.010) == []
    assert k.tick(0.016) == [cc(15, 3)]  # only the latest position
    assert k.tick(0.040) == []


def test_tap_tempo():
    time = Knob("Time", 29, wide=(1, 2000), interval=0)
    tap = TapTempo("Tap", time)
    assert tap.press(10.0) == []
    assert tap.press(10.5) == [cc(29, 3), cc(30, 116)]  # 500 ms
    tap.press(11.0)
    assert tap.press(11.4) == [cc(29, 3), cc(30, 467 & 0x7F)]  # average of 500, 500, 400 = 467
    assert tap.press(14.0) == []  # long pause starts over
    assert time.pos == 467


def test_console_lines():
    assert parse_console_line("\x1b[0;32mI (1234) bridge: amp: preamp_a_gain = 72   (60 00 00 52)\x1b[0m") == \
        ("param", "preamp_a_gain", 72)
    assert parse_console_line("preamp_a_gain                      60 00 00 52  = 72 (0x48)") == \
        ("param", "preamp_a_gain", 72)
    assert parse_console_line("katana> I (99) bridge: amp: channel = B2") == ("channel", 5)
    assert parse_console_line('I (5) bridge: patch "X": 19 of 19 blocks received. Type ...') == ("reread",)
    assert parse_console_line("I (5) bridge: amp: UNMAPPED 60 00 7F 00 = 01") is None


class FakeWire:
    def __init__(self):
        self.sent, self.inbox = [], []

    def send_sysex(self, body):
        self.sent.append(list(body))

    def send_raw(self, data):
        self.sent.append(bytes(data))

    def poll(self):
        out, self.inbox = self.inbox, []
        return out

    def close(self):
        pass


def test_wire_transport_frames():
    w = FakeWire()
    t = WireTransport(w)
    t.write("preamp_a_gain", 0x3B)
    assert ks.hexs(w.sent[-1]) == "41 00 01 05 0C 12 60 00 00 52 3B 13"  # as captured from BOSS TONE STUDIO
    t.read(["delay_delay_time"])
    t.poll()
    assert ks.parse(w.sent[-1])["command"] == ks.RQ1
    w.inbox = [("sysex", ks.dt1((0x60, 0, 0x05, 0x62), [3, 116])), ("sysex", ks.dt1(ks.ADDR_CHANNEL, [0, 3]))]
    assert t.poll() == [("param", "delay_delay_time", 500), ("channel", 3)]


def test_board_against_simulated_amp():
    pedals = [P.amp(), P.channel(), P.delay(), P.modfx()]
    sim = SimTransport(log=lambda *_: None)
    b = Board(pedals, sim)
    for i in range(3):
        b.tick(i)
    amp, chan = pedals[0], pedals[1]
    gain = amp.controls[1]
    assert chan.controls[0].active == 1
    assert gain.amp_value() == ccmap.scale_out(ccmap.BY_CC[15], sim.store[1]["preamp_a_gain"])
    # switch to B1: knobs lose pickup where the new channel differs
    b.output(chan.controls[0].press(4))
    b.tick(10)
    assert chan.controls[0].active == 4
    assert gain.amp_value() == ccmap.scale_out(ccmap.BY_CC[15], sim.store[4]["preamp_a_gain"])
    # turning the amp's own knob is reported and followed
    sim.turn_amp_knob("delay_delay_time", 1500)
    b.tick(11)
    assert pedals[2].controls[1].amp_value() == 1500
    # the MOD rate knob writes the active type's rate
    b.output(pedals[3].controls[1].move(127, 12))  # crosses any value: picked up
    t = sim.store[4]["fx1_fx_type"]
    assert sim.writes[-1] == (ccmap.per_type_name("fx1", 0, t), 100)


def test_eq_shows_db_and_every_pedal_builds():
    row = ccmap.BY_CC[113]
    assert ccmap.show(row, 20) == "+0 dB" and ccmap.show(row, 26) == "+6 dB" and ccmap.show(row, 14) == "-6 dB"
    pedals = [f() for f in P.ALL.values()]
    keys = [c.key for p in pedals for c in p.controls if getattr(c, "key", None)]
    assert len(keys) == len(set(keys)), "two switches on one key"
    sim = SimTransport(log=lambda *_: None)
    b = Board(pedals, sim)
    for i in range(3):
        b.tick(i)
    eq = next(p for p in pedals if p.name == "eq")
    low = eq.controls[0]
    assert b.amp_units_of(low).endswith("dB")
    b.output(low.move(127, 5))
    b.output(low.move(64, 6))
    assert sim.writes[-1] == ("eq_low_gain", 20)  # centre of the knob = 0 dB
    gate = next(p for p in pedals if p.name == "gate")
    b.output(gate.controls[2].press())
    assert sim.writes[-1][0] == "ns1_on_off"


def test_chain_switch_writes_chain_ptn():
    m = ccmap.Mapper()
    assert m.to_amp(cc(62, 2)) == [("param", "chain_ptn", 2)]
    amp = P.amp()
    chain = next(c for c in amp.controls if c.label == "Chain")
    assert chain.move(1, 0) == [cc(62, 1)]


def test_save_writes_current_channel_only():
    m = ccmap.Mapper()
    assert m.to_amp(cc(60, 127))[0][0] == "status"  # channel unknown: nothing written
    m.from_amp(("channel", 0))
    assert [a for a in m.to_amp(cc(60, 127)) if a[0] == "raw"] == []  # Panel cannot be saved
    m.from_amp(("channel", 5))
    assert m.to_amp(cc(60, 127))[0] == ("raw", (0x7F, 0, 1, 4), [0, 5])
    w = FakeWire()
    WireTransport(w).write_raw((0x7F, 0, 1, 4), [0, 5])
    assert ks.parse(w.sent[-1])["addr"] == (0x7F, 0, 1, 4)


def test_save_button_through_board():
    pedals = [P.channel()]
    sim = SimTransport(log=lambda *_: None)
    logs = []
    b = Board(pedals, sim, log=logs.append)
    b.tick(0)
    chan, save = pedals[0].controls
    b.output(chan.press(3))
    b.output(save.press())
    assert sim.writes[-1] == ((0x7F, 0, 1, 4), [0, 3]) and "A3" in logs[-1]
