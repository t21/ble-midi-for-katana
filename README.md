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
| `test_peer/` | Firmware for a second board (Waveshare ESP32-C6-Zero): raw MIDI between the Mac's USB serial and a 3.3 V wire to the bridge, for testing without DIN parts |
| `tools/pedals/` | Prototype pedals in Python: the pedal behaviour, the CC/PC map the bridge will use, a window to play them |
| `tools/hil/` | Python tools and pytest hardware-in-the-loop tests, through the test peer (`--serial`) or a USB-MIDI interface (`--port`) |
| `docs/` | Plan, wiring, test rig options |

## Build and flash

Builds run in Docker (`espressif/idf:v6.1.1`); flashing and the monitor run on the computer from a project-local
Python environment. Step by step, including which port is which board: [docs/setup-macos.md](docs/setup-macos.md).

```sh
make venv                                   # once
make build                                  # bridge + test peer, in Docker
make ports
make flash-bridge PORT=/dev/cu.usbmodemXXXX
make monitor-bridge PORT=/dev/cu.usbmodemXXXX
make flash-peer PORT=/dev/cu.usbmodemYYYY
```

First connection: power the amp, hold its Bluetooth button until the indicator flashes fast (pairing mode),
make sure no phone running BOSS TONE STUDIO is connected (the amp accepts one BLE-MIDI connection),
then reset the bridge. The log shows `BLE-MIDI link ready` and the amp's Identity Reply.

## Tests

```sh
cmake -S test/host -B build-host && cmake --build build-host && ctest --test-dir build-host
python tools/hil/midi_probe.py --list
KB_MIDI_PORT="UM-ONE" pytest tools/hil -v     # needs the rig, see docs/test-rig.md
```

## Testing without DIN parts (C6-Zero test peer)

```sh
make flash-peer PORT=/dev/cu.usbmodemYYYY   # the Zero
```

Wire Zero GPIO21 -> bridge GPIO20, bridge GPIO21 -> Zero GPIO20, GND to GND, each board on its own USB.
Then, with the bridge connected to the amp:

```sh
python tools/hil/midi_probe.py --list                                   # find the Zero's port
python tools/hil/midi_probe.py --serial /dev/cu.usbmodemXXXX identity
KB_SERIAL=/dev/cu.usbmodemXXXX pytest tools/hil -v
```

The Zero's USB port carries only raw MIDI bytes; its log goes to UART0 (GPIO16/17).

## Status LED

The N8's onboard RGB LED shows the Bluetooth state: off = not scanning, blinking blue = scanning for the amp,
fast blue = connecting, green = connected and ready, red for 3 s = the amp did not answer the connection attempt, pairing failed, or the link dropped.
The pin is `KB_STATUS_LED_GPIO` (default GPIO8) in `make menuconfig`.

To check that the bridge reconnects after a lost link and that the LED follows, run the connection tests:
[docs/connection-tests.md](docs/connection-tests.md).

## Trying parameters

The bridge has a serial command line for reading and writing any amp parameter by name: see
[docs/parameter-console.md](docs/parameter-console.md).

## Prototype pedals on the Mac

Every planned pedal (amp, channel switcher, boost, delay with tap tempo, reverb, EQ, noise gate, volume, MOD/FX) runs as a Python
window that plays the amp through the bridge, before any pedal hardware exists: `make pedals`. See
[docs/pedal-prototypes.md](docs/pedal-prototypes.md).

The first hardware pedal (amp pedal: 8 encoders, a 2.4" display, Bright footswitch) has a parts list and
step-by-step wiring in [docs/amp-pedal-hardware.md](docs/amp-pedal-hardware.md).

## Protocol notes and credits

The KATANA-AIR details come from community reverse engineering, not from BOSS documentation:
[BeFeast/katana-air-studio](https://github.com/BeFeast/katana-air-studio) (model ID `00 00 00 50`, editor mode,
address map), [Shiina-Tak1/katana-air-win-host](https://github.com/Shiina-Tak1/katana-air-win-host)
(BLE transport, encryption requirement, timestamp-before-F7 quirk) and
[s4mdf0o1/TuxKatana](https://github.com/s4mdf0o1/TuxKatana) (Katana MkII SysEx format).
The KATANA-AIR EX uses the same addresses but a 3-byte model ID, `F0 41 00 01 05 0C ...`, taken from a
Bluetooth capture of BOSS TONE STUDIO (see `docs/plan.md`). That is the default; set
`KB_KATANA_MODEL_ID`/`KB_KATANA_MODEL_ID_LEN` to `0x50`/`4` in menuconfig for an original AIR.
