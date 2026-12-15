# Hardware-in-the-loop test rig options

None of these need a Raspberry Pi. Prices are rough street prices (USD, Dec 2026) and exclude the bridge itself (~$10 board + ~$5 DIN parts).

| | Rig | What it tests | Extra cost | Automation |
|---|---|---|---|---|
| **A** | **Mac + USB-MIDI interface + the real amp.** USB-MIDI OUT -> bridge DIN IN, bridge DIN OUT -> USB-MIDI IN. `tools/hil` runs on the Mac. | Full real path incl. the amp's BLE quirks | $30-45 (Roland UM-ONE mk2 or CME U2MIDI Pro) | pytest on demand; amp must be on and in range, phone app disconnected |
| **B** | **A + a second ESP32-C6 as a fake amp.** The second board advertises `KATANA-AIR MIDI`, requires an encrypted link and answers Identity/RQ1 with canned data. | Everything except the real amp; repeatable, can inject odd packet splits and disconnects | +$10 | Fully scriptable, runs unattended |
| **C** | **Two ESP32-C6, no USB-MIDI interface.** The second board is both the DIN peer (wired to the bridge's DIN jacks, driven from the Mac over USB serial) and the fake amp. | Same as B, but DIN is tested against our own UART, not third-party MIDI gear | +$10-15 | Fully scriptable, cheapest |
| **D** | **Any of A-C + a GitHub self-hosted runner** on the Mac (free, must be awake) or a small always-on Linux box (e.g. Pi Zero 2 W kit ~$35-45, or an old laptop). CI flashes the bridge with esptool and runs `pytest tools/hil`. | Same as the rig it drives, on every push | $0 (Mac) / $35-45 | CI job `hil` in `.github/workflows/ci.yml` (commented out until the runner exists) |

Recommendation: start with **A** (you will want a USB-MIDI interface anyway to test with real DIN gear and BOSS-style SysEx),
add the fake-amp board from **B** when the code starts changing often, and add **D** on the Mac when you want every push tested.
Avoid the $5-10 unbranded USB-MIDI cables: many of them corrupt or drop SysEx.

Useful extra: a cheap 8-channel USB logic analyzer (~$10-15, works with PulseView/sigrok) to look at the DIN UART lines.
