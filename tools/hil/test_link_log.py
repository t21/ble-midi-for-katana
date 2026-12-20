"""Offline tests for the log reader the connection tests rely on (run in CI)."""
import link_log

# Lines as the N8 printed them (first connection taken from a real log on 2026-12-20).
BOOT_AND_CONNECT = """\
I (248) app_init: App version:      1319fb3
I (469) ble: scanning for "KATANA-AIR"...
I (470) led: scanning
I (164099) ble: found amp fb:b7:d0:33:04:36 (random), rssi -66, connecting (interval 12-24 x 1.25 ms)
I (164100) led: connecting
I (164449) ble: connected (interval 24 x 1.25 ms, timeout 400 x 10 ms), known amp, encrypting
I (164629) ble: link encrypted
I (165139) ble: BLE-MIDI link ready (MTU 96)
I (165140) led: ready
I (170329) bridge: patch "KATANA": 18 of 19 blocks received. Type 'list <text>' to see values.
""".splitlines()

DROP_AND_RESUME = """\
W (200000) ble: dropping the link on request (test)
W (200050) ble: disconnected (reason 0x216)
I (200051) led: error (red for 3 s)
W (200052) bridge: amp connection lost
I (201060) ble: scanning for "KATANA-AIR"...
I (201300) ble: found amp fb:b7:d0:33:04:36 (random), rssi -60, connecting (interval 12-24 x 1.25 ms)
I (201700) ble: connected (interval 24 x 1.25 ms, timeout 400 x 10 ms), known amp, encrypting
I (201900) ble: link encrypted
I (202400) ble: BLE-MIDI link ready (MTU 96)
I (203060) led: ready
I (207000) bridge: patch "KATANA": 19 of 19 blocks received. Type 'list <text>' to see values.
""".splitlines()


def kinds(events):
    return [k for k, _, _ in events]


def test_boot_sequence():
    ev = link_log.parse(BOOT_AND_CONNECT)
    assert kinds(ev) == ["boot", "scanning", "led", "found", "led", "connected", "encrypted", "ready", "led", "patch"]
    assert ev[0][1] == "1319fb3"
    assert ev[5][1] == "known amp"
    assert ev[-1][1] == "18"
    assert link_log.led_states(ev) == ["scanning", "connecting", "ready"]


def test_drop_sequence():
    ev = link_log.parse(DROP_AND_RESUME)
    assert ("disconnected", "0x216") == ev[0][:2]
    assert link_log.reason_text(int(ev[0][1], 16)).startswith("the bridge closed")
    # Red hides scanning/connecting; the LED task logs the state shown once red ends.
    assert link_log.led_states(ev) == ["error", "ready"]
    assert "pairing" not in kinds(ev)


def test_colour_codes_and_noise_ignored():
    assert link_log.parse_line("\x1b[0;32mI (470) led: scanning\x1b[0m") == ("led", "scanning")
    assert link_log.parse_line("katana> ") is None
    assert link_log.parse_line("I (1) led: status LED on GPIO8 not available") is None
    assert link_log.parse_line("W (5) ble: connection attempt failed: 13 (timeout: the amp did not answer)") == (
        "attempt_failed",
        "13",
    )
    assert link_log.parse_line("I (7) ble: amp requires encryption for notifications, pairing now") == ("pairing", "")


def test_in_order():
    seq = ["off", "scanning", "connecting", "scanning", "connecting", "ready"]
    assert link_log.in_order(seq, ["scanning", "connecting", "ready"])
    assert not link_log.in_order(seq, ["ready", "scanning"])
    assert link_log.in_order(seq, [])


def test_prompt_on_same_line():
    line = "katana> W (12170) ble: disconnected (reason 0x216)"
    assert link_log.parse_line(line) == ("disconnected", "0x216")
    assert link_log.log_ms(line) == 12170
    assert link_log.parse_line("katana> katana> I (5) led: ready") == ("led", "ready")
