# Setup plan: 5-pin DIN to BLE MIDI bridge for the KATANA-AIR EX

## Answers first

- **SysEx is not USB-only.** SysEx is a MIDI message type, independent of transport. It works over 5-pin DIN, USB and BLE-MIDI. (The KATANA MkII is edited over USB only because it has no DIN or Bluetooth MIDI port.)
- **The KATANA-AIR speaks standard BLE-MIDI**, not a proprietary GATT service. It advertises as `KATANA-AIR MIDI` with the standard BLE-MIDI service and characteristic, and BOSS TONE STUDIO talks to it with ordinary Roland DT1/RQ1 SysEx over that link.
- **The bridge must be a BLE central** (like a phone): it scans for the amp, connects, pairs, and subscribes. The amp is the peripheral.
- **Pairing/encryption is required.** The amp rejects notification subscriptions on an unencrypted link, so the bridge bonds with it once (Just Works) and reconnects afterwards.
- **One BLE-MIDI connection at a time.** While the bridge is connected, the phone app cannot be, and the other way round.

## Protocol facts we rely on

| Item | Value | Confidence |
|---|---|---|
| BLE service / characteristic | `03B80E5A-EDE8-4B33-A751-6CE34EC4C700` / `7772E5DB-3868-4112-A1A9-F2669D106BF3` | Confirmed by two projects (original AIR) |
| Framing quirk | Every SysEx F7 must be preceded by its own timestamp byte, or the amp silently drops it (this is what the BLE-MIDI spec says anyway) | Confirmed by two projects |
| Roland header | `F0 41 00 00 00 00 50 <12 DT1 / 11 RQ1> <addr x4> <data> <sum> F7` | Model `00 00 00 50` verified on the original AIR |
| Editor mode | DT1 `7F 00 00 01` = `01`; needed before parameter writes/notifications | Verified on original AIR |
| Channel select | DT1 `00 01 00 00` = `00 <0..6>` (Panel, A1-A3, B1-B3) | Verified on original AIR |
| Active patch | `60 00 xx xx`, 19 blocks x 128 bytes; amp type at `60 00 00 51` | Verified on original AIR |
| **AIR EX** | Header `F0 41 00 01 05 0C <cmd> ...` (device 00, 3-byte model `01 05 0C`), same addresses. Physical knobs send DT1 `60 00 xx xx` while editor mode is on (gain = `60 00 00 52`) | Confirmed 2026-12-20 from a BOSS TONE STUDIO capture on Thomas's AIR EX |

## Platform: ESP32-C6 with ESP-IDF + NimBLE

The ESP32-C6 is a good fit: BLE 5 central role with NimBLE, two free UARTs for DIN, cheap DevKit with USB-C power, mature ESP-IDF (v6.1) in C. The skeleton builds for it today.

Trade-offs vs. the other candidates:
- **vs ESP32-S3**: the S3 has native USB OTG, so it could also appear as a USB-MIDI device on a computer. The C6 only has USB serial/JTAG, so a USB-MIDI port would need a different chip. Not needed for the DIN-to-BLE goal.
- **vs nRF52840**: much lower power and a very good BLE stack (Zephyr), but more setup effort. Worth reconsidering only for battery-powered pedals.

**Power consumption (rough estimates, not measured):** with a BLE connection held open and no power management, an ESP32-C6 typically draws a few tens of mA, an ESP32-S3 noticeably more (dual core, 240 MHz), and an nRF52840 single-digit mA. On USB power none of this matters (USB gives 500 mA, the DIN parts add ~5 mA per port). If the box or the pedals later run on batteries, enable ESP-IDF power management and light sleep on the C6, or use an nRF52840 for the pedal side.

## Architecture

```
DIN IN --UART1 31250--> midi_stream --> msgbuf --> BLE-MIDI framing --> GATT write-no-rsp --> amp
amp --> notifications --> BLE-MIDI decoder --> msgbuf --> UART1 --> DIN OUT
```

- `components/midi_core` is pure C with host unit tests (running status, real-time inside SysEx, multi-packet SysEx, timestamp edge cases, Roland checksums).
- NimBLE central: scan by name prefix `KATANA-AIR`, connect, encrypt/bond, discover, subscribe, MTU exchange; auto-reconnect; stale bonds are re-paired.
- Pass-through by default. Later: an optional mapping layer so plain CC/PC messages from pedals become KATANA SysEx (then any off-the-shelf MIDI pedal works too).

## Getting started (macOS)

1. Order: ESP32-C6-DevKitC-1, 2 DIN jacks, H11L1 optocoupler, resistors/diode (see docs/hardware.md), and a USB-MIDI interface (rig option A).
2. Install ESP-IDF v6.1.x (Espressif installer or `install.sh esp32c6`).
3. `idf.py set-target esp32c6 build flash monitor`.
4. Put the amp in Bluetooth pairing mode, close BOSS TONE STUDIO on the phone, reset the bridge, check the log for `BLE-MIDI link ready` and the Identity Reply. Note the model ID (AIR EX!).
5. Wire DIN, then `python tools/hil/midi_probe.py --port <interface> identity`, `channel 4`, `read 60000051 1`.

## Milestones

1. Board talks to the amp over BLE (no DIN yet): connect, bond, identity, editor mode, channel switch.
2. DIN IN -> amp: SysEx from the Mac through a USB-MIDI interface changes the amp.
3. Amp -> DIN OUT: knob changes on the amp appear on the Mac.
4. Fake-amp test peer firmware and automated HIL tests (rig B/C), optional self-hosted runner (D).
5. CC/PC-to-SysEx mapping layer, config stored in NVS.
6. First simulated pedal: pots and buttons -> DIN MIDI -> bridge -> amp.

## Test rig options

See docs/test-rig.md: A) Mac + USB-MIDI interface + the amp (~$30-45), B) A plus a second C6 as fake amp (+$10), C) two C6 boards and no interface (+$10-15), D) any of these plus a GitHub self-hosted runner (Mac free, or a ~$35-45 always-on box). Recommended path: A, then B, then D.

## Sources

- https://github.com/Shiina-Tak1/katana-air-win-host (HOST-INTERFACES.md section 7: BLE transport)
- https://github.com/BeFeast/katana-air-studio (crates/katana-air-ble: model ID, addresses, framing)
- https://deepwiki.com/s4mdf0o1/TuxKatana/6.1-sysex-message-format (KATANA MkII SysEx format)
- https://components.espressif.com/components/espressif/ble_midi (Espressif BLE-MIDI component, central example)
- https://support.roland.com/hc/en-us/articles/10846964133659 (AIR/AIR EX Bluetooth MIDI connection notes)
