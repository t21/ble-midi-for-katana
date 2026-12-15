# ble-midi-for-katana

A small box that bridges **5-pin DIN MIDI** to **Bluetooth LE MIDI** for the BOSS **KATANA-AIR / KATANA-AIR EX**,
so ordinary MIDI gear (and, later, home-made pedals with pots and buttons) can control the amp with SysEx.

```
 DIN MIDI gear / pedals ──DIN──▶ [ ESP32-C6 bridge ] ──BLE-MIDI──▶ KATANA-AIR (EX)
                         ◀─DIN──                    ◀──────────
```

- The amp is a standard BLE-MIDI *peripheral* (service `03B80E5A-…`, advertised as `KATANA-AIR MIDI`),
  so the bridge is a BLE *central*: it scans, connects, pairs (Just Works, bonded) and subscribes.
- Everything is passed through untouched, SysEx included. Roland DT1/RQ1 messages sent into DIN IN reach the amp,
  and the amp's replies and knob-change reports come out of DIN OUT.
- On connect the bridge sends an Identity Request (reply is logged) and "editor mode on", which the amp needs
  before it accepts parameter writes and reports changes.

Status: skeleton. Builds for ESP32-C6, unit tests pass, **not yet tried against a real amp.**

## Layout

| Path | What |
|---|---|
| `components/midi_core/` | Pure C, host-testable: MIDI stream parser, BLE-MIDI framing, Roland SysEx + KATANA addresses |
| `main/` | ESP-IDF app: NimBLE central (`ble_central.c`), DIN UART (`din_midi.c`), bridge tasks (`main.c`), `Kconfig.projbuild` |
| `test/host/` | Unit tests for `midi_core` (gcc + ASan/UBSan, no IDF needed) |
| `tools/hil/` | Python (mido) tools and pytest hardware-in-the-loop tests via a USB-MIDI interface |
| `docs/` | Plan, wiring, test rig options |

## Build and flash (ESP-IDF v6.1)

```sh
# once: install ESP-IDF v6.1.x, see https://docs.espressif.com/projects/esp-idf/en/stable/esp32c6/get-started/
. $IDF_PATH/export.sh
idf.py set-target esp32c6
idf.py menuconfig          # "Katana BLE MIDI bridge": pins, model ID, options
idf.py build flash monitor
```

First connection: power the amp, hold its Bluetooth button until the indicator flashes fast (pairing mode),
make sure no phone running BOSS TONE STUDIO is connected (the amp accepts one BLE-MIDI connection),
then reset the bridge. The log shows `BLE-MIDI link ready` and the amp's Identity Reply.

## Tests

```sh
cmake -S test/host -B build-host && cmake --build build-host && ctest --test-dir build-host
pip install -r tools/hil/requirements.txt
python tools/hil/midi_probe.py --list
KB_MIDI_PORT="UM-ONE" pytest tools/hil -v     # needs the rig, see docs/test-rig.md
```

## Protocol notes and credits

The KATANA-AIR details come from community reverse engineering, not from BOSS documentation:
[BeFeast/katana-air-studio](https://github.com/BeFeast/katana-air-studio) (model ID `00 00 00 50`, editor mode,
address map), [Shiina-Tak1/katana-air-win-host](https://github.com/Shiina-Tak1/katana-air-win-host)
(BLE transport, encryption requirement, timestamp-before-F7 quirk) and
[s4mdf0o1/TuxKatana](https://github.com/s4mdf0o1/TuxKatana) (Katana MkII SysEx format).
The AIR EX may use a different model ID; check the Identity Reply and set it in menuconfig.
