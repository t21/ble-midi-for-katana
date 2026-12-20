"""Connection tests between the bridge (N8) and the amp, including the status LED.

They run on real hardware through the N8's serial console and read the LED state from the
log ("I (ms) led: ready"), so they check what the firmware tells the LED to show. The colours
themselves are covered by the host tests and by one look at the board.

Run from the repository root, with the amp on, BOSS TONE STUDIO closed and no monitor open
on the port (see docs/connection-tests.md):

  KB_CONSOLE=/dev/cu.usbmodemXXXX .venv/bin/python -m pytest tools/hil/test_link_hil.py -v -s

Optional:
  KB_DROPS=5           how many drop-and-resume rounds (default 3)
  KB_MANUAL=1          also run the tests that ask you to switch the amp off and on
  KB_ALLOW_REPAIR=1    also run the test that deletes the stored pairing and pairs again
Skipped when KB_CONSOLE is not set.
"""
import os
import re
import time

import pytest

import link_log

CONSOLE = os.environ.get("KB_CONSOLE")
DROPS = int(os.environ.get("KB_DROPS", "3"))
MANUAL = os.environ.get("KB_MANUAL") == "1"
ALLOW_REPAIR = os.environ.get("KB_ALLOW_REPAIR") == "1"

CONNECT_TIMEOUT = 90  # amp switched on until the link is ready
RESTART_TIMEOUT = int(os.environ.get("KB_RESTART_TIMEOUT", "300"))  # N8 restart until ready (seen: 164 s)
RESUME_TIMEOUT = 30  # dropped link until it is ready again
ERROR_S = 3.0  # how long the LED shows red

pytestmark = pytest.mark.skipif(not CONSOLE, reason="set KB_CONSOLE to the N8's console port")


@pytest.fixture(scope="module")
def bridge():
    from bridge_console import BridgeConsole

    os.makedirs("results", exist_ok=True)
    logfile = time.strftime("results/link-tests-%Y%m%d-%H%M%S.log")
    b = BridgeConsole(CONSOLE, logfile=logfile)
    print(f"\nfull log: {logfile}")
    # Opening the port may restart the N8. Either way, wait until the bridge is connected.
    time.sleep(3)
    if b.link().get("ready") != "1":
        assert b.wait_ready(0, RESTART_TIMEOUT) is not None, (
            "the bridge did not connect to the amp. Is the amp on, close by, and is no phone connected to it?"
        )
    yield b
    b.close()


def explain(events):
    return "\n".join(line for _, _, line in events)


def assert_resumed(b, since, timeout=RESUME_TIMEOUT, expect_reason=None):
    """After a link loss starting at `since`: red, scanning, connecting, green, patch read again."""
    ev, m = b.wait_event("disconnected", since, 15)
    assert ev, "no disconnect was logged:\n" + "\n".join(b.lines(since))
    code = int(ev[1], 16)
    if expect_reason is not None:
        assert code == expect_reason, f"disconnect reason 0x{code:x} ({link_log.reason_text(code)})"
    t0 = time.monotonic()
    done = b.wait_ready(m, timeout)
    took = time.monotonic() - t0
    events = b.events(since)
    assert done is not None, (
        f"the link did not come back within {timeout} s. If the amp's Bluetooth light is steady blue, "
        "another device (iPad/iPhone) took the connection:\n" + explain(events)
    )
    # Give the LED its 3 s of red, so the step to green is logged too.
    time.sleep(max(0.0, ERROR_S + 0.5 - took))
    events = b.events(since)
    # Reconnect time from the N8's own clock: disconnect to "BLE-MIDI link ready" (the patch read comes after).
    down = next((link_log.log_ms(l) for k, _, l in events if k == "disconnected"), None)
    up = next((link_log.log_ms(l) for k, _, l in reversed(events) if k == "ready"), None)
    if down is not None and up is not None and up >= down:
        took = (up - down) / 1000
    steps = [k for k, _, _ in events]
    assert link_log.in_order(steps, ["disconnected", "scanning", "found", "connected", "ready", "patch"]), (
        "the bridge did not go through scan, connect, ready, patch read:\n" + explain(events)
    )
    # Red shows for 3 s and hides blue meanwhile, so blue only appears if the resume took longer.
    leds = link_log.led_states(events)
    assert leds and leds[0] == "error", f"LED did not turn red first: {leds}"
    assert leds[-1] == "ready", f"LED ended on {leds[-1]}, not green: {leds}"
    if took > ERROR_S + 1:
        assert "scanning" in leds or "connecting" in leds, f"no blue while reconnecting for {took:.0f} s: {leds}"
    info = b.link()
    assert info.get("ready") == "1" and info.get("led") == "ready", f"link: {info}"
    return took, events


def test_connected_and_green(bridge):
    """Starting point: connected, encrypted, LED green."""
    info = bridge.link()
    assert info, "no answer to 'link': is this the N8's console port (CH343)?"
    assert info["connected"] == "1" and info["ready"] == "1", info
    assert info["encrypted"] == "1", "link is not encrypted"
    assert info["bonded"] == "1", "no stored pairing with the amp"
    assert info["led"] == "ready", f"LED shows {info['led']}, not green"


def test_amp_answers(bridge):
    """MIDI flows both ways: the amp answers a parameter read."""
    out = bridge.cmd("get preamp_a_gain", settle=3, expect=r"preamp_a_gain .*= \d|no answer")
    assert any(re.search(r"preamp_a_gain .*= \d", l) for l in out), "\n".join(out)


@pytest.mark.parametrize("round_", range(1, DROPS + 1))
def test_drop_and_resume(bridge, round_):
    """The bridge drops the link; it must reconnect with its stored keys, without pairing again."""
    before = bridge.link()
    m = bridge.mark()
    out = bridge.cmd("link drop", settle=2, expect=r"LINK DROP")
    assert any("LINK DROP ok" in l for l in out), "\n".join(out)
    took, events = assert_resumed(bridge, m, expect_reason=0x216)
    kinds = [k for k, _, _ in events]
    assert "pairing" not in kinds, "the bridge paired again instead of using its stored keys"
    connected = [d for k, d, _ in events if k == "connected"]
    assert connected and connected[-1] == "known amp", connected
    after = bridge.link()
    assert int(after["drops"]) == int(before["drops"]) + 1
    assert int(after["connects"]) == int(before["connects"]) + 1
    print(f"round {round_}: back in {took:.1f} s")
    # MIDI really flows again.
    test_amp_answers(bridge)


def test_restart_reconnects_without_pairing(bridge):
    """After an N8 restart the bridge finds the amp again and reuses the stored pairing.

    The amp has sometimes stayed invisible for minutes after an N8 restart, so this test
    allows KB_RESTART_TIMEOUT seconds (default 300) and prints how long it took."""
    m = bridge.mark()
    bridge.cmd("restart", settle=1)
    ev, m2 = bridge.wait_event("boot", m, 15)
    assert ev, "the N8 did not restart"
    t0 = time.monotonic()
    assert bridge.wait_ready(m2, RESTART_TIMEOUT) is not None, "no reconnect after restart:\n" + explain(
        bridge.events(m)
    )
    found = [l for k, _, l in bridge.events(m2) if k == "found"]
    print(f"\n    connected {time.monotonic() - t0:.0f} s after the restart; {found[:1]}")
    time.sleep(1)
    events = bridge.events(m2)
    assert "pairing" not in [k for k, _, _ in events], "paired again after a restart"
    leds = link_log.led_states(events)
    assert link_log.in_order(leds, ["scanning", "connecting", "ready"]), leds
    assert bridge.link().get("led") == "ready"


@pytest.mark.skipif(not MANUAL, reason="set KB_MANUAL=1: needs you to switch the amp off and on")
def test_amp_power_cycle(bridge):
    """A real link loss: the amp disappears, the bridge shows red, scans, and reconnects when it is back."""
    m = bridge.mark()
    print("\n>>> Switch the AMP OFF now (you have 60 s). Leave it off until asked.")
    ev, m2 = bridge.wait_event("disconnected", m, 60)
    assert ev, "no disconnect within 60 s"
    code = int(ev[1], 16)
    print(f"    disconnected: 0x{code:x} ({link_log.reason_text(code)})")
    time.sleep(5)
    leds = link_log.led_states(bridge.events(m))
    assert link_log.in_order(leds, ["error", "scanning"]), f"LED went {leds} after the amp was switched off"
    assert bridge.link().get("led") == "scanning", "LED should blink blue while the amp is off"
    print(">>> Switch the AMP ON again now.")
    t0 = time.monotonic()
    assert bridge.wait_ready(m2, CONNECT_TIMEOUT) is not None, "did not reconnect after the amp came back:\n" + (
        explain(bridge.events(m))
    )
    print(f"    back {time.monotonic() - t0:.1f} s after the prompt")
    time.sleep(1)
    info = bridge.link()
    assert info["ready"] == "1" and info["led"] == "ready", info
    test_amp_answers(bridge)


@pytest.mark.skipif(not MANUAL, reason="set KB_MANUAL=1: needs you to switch the amp off")
def test_amp_absent_keeps_scanning(bridge):
    """With the amp off for a minute the bridge keeps scanning (blue blink) and never shows green."""
    m = bridge.mark()
    print("\n>>> Switch the AMP OFF and keep it off for about 70 s.")
    ev, _ = bridge.wait_event("disconnected", m, 60)
    assert ev, "no disconnect within 60 s"
    time.sleep(60)
    info = bridge.link()
    assert info["connected"] == "0" and info["led"] == "scanning", info
    kinds = [k for k, _, _ in bridge.events(m)]
    assert "host_reset" not in kinds, "the BLE stack reset while scanning"
    print(">>> Switch the AMP ON again.")
    assert bridge.wait_ready(bridge.mark(), CONNECT_TIMEOUT) is not None, "did not reconnect"


@pytest.mark.skipif(not ALLOW_REPAIR, reason="set KB_ALLOW_REPAIR=1: deletes the stored pairing and pairs again")
def test_forget_and_pair_again(bridge):
    """Without stored keys the bridge pairs again on its own (Just Works) and ends up green."""
    m = bridge.mark()
    out = bridge.cmd("link forget", settle=2, expect=r"LINK FORGET")
    assert any("LINK FORGET ok" in l for l in out), "\n".join(out)
    bridge.cmd("link drop", settle=2, expect=r"LINK DROP")
    took, events = assert_resumed(bridge, m, timeout=CONNECT_TIMEOUT)
    connected = [d for k, d, _ in events if k == "connected"]
    assert connected and connected[-1] == "not paired yet", connected
    assert "pairing" in [k for k, _, _ in events], "expected a new pairing"
    assert bridge.link().get("bonded") == "1"
