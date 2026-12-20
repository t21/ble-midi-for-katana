# Prototype pedals on the Mac

Before building pedal hardware, every pedal from the Pedal plan, plus EQ, noise gate and volume, runs as a Python program on the Mac:
a window with sliders for the pots and buttons (with LEDs) for the footswitches. The program behaves
the way the pedal firmware will: knobs send MIDI CC with pickup and a rate limit, switches send CC or
Program Change, and LEDs follow what the amp reports. Everything you learn here goes straight into
the firmware tables.

```
 window (pedals)  --CC/PC-->  mapping (ccmap.py)  --parameter writes-->  transport  -->  bridge  --BLE-->  amp
                  <--CC/PC--                       <--amp reports-------             <--
```

The mapping from CC/PC to KATANA parameters (`tools/pedals/pedalsim/ccmap.py`) is what the bridge
firmware will do later. Until then it runs in Python, so the bridge needs no new firmware.

## The pedals

| Pedal | Knobs | Switches (key) |
|---|---|---|
| `amp` | Type (5 panel amps; `--hidden-amps` adds 21), Gain, Volume, Bass, Middle, Treble, Presence, Chain (effect order 1-3, values not confirmed by ear) | Bright (t) |
| `channel` | none | Panel, A1-A3, B1-B3 (keys 0-6), LED on the active channel; Save (no key) |
| `boost` | Type (22), Drive, Tone, Bottom, Level, Direct mix (clean blend), Solo level | On (b), Solo (s) |
| `delay` | Type (11), Time 1-2000 ms, Feedback, Level | On (d), Tap tempo (space bar) |
| `reverb` | Type (7), Time, Level | On (r) |
| `eq` | Low, Low-mid, High-mid, High, Level (centre = 0 dB) | On (q) |
| `gate` | Threshold, Release | On (g) |
| `volume` | Volume, as a treadle would send it (CC 7) | none |
| `modfx` | Type, Rate, Depth, Level, for MOD or FX | Edit MOD/FX (e), MOD on (m), FX on (f) |

`all` opens all nine side by side.

EQ, noise gate, booster solo and bright are only in BOSS TONE STUDIO, not on the amp's panel. The sweep
of 2026-12-20 shows the amp accepts all of them. Not added on purpose: the blocks the Katana map lists but
the amp lacks (a separate compressor, chorus, pedal wah, second noise gate and foot volume). The amp
refuses their on/off switch. A compressor is a MOD/FX type instead. Click into the window before using the keys.

A knob label in red means the knob is not picked up: the amp has a different value (after a channel
change, or after you turned the amp's own knob). Turn the slider past the amp's value, shown on the
right, and it takes over. `--no-pickup` turns this off so you can compare.

## 1. Once: update the project Python

In Terminal, in the project folder:

```sh
cd ~/Projects/ble-midi-for-katana
git pull
.venv/bin/python -c "import tkinter; print('tkinter ok')"
```

If the last line prints `tkinter ok`, go on. If it says `No module named '_tkinter'`, rebuild the
environment with uv's own Python, which includes tkinter:

```sh
rm -rf .venv
make venv
```

## 2. Try the pedals without hardware

```sh
make pedals
```

This opens all nine pedals against a simulated amp with seven channels of random settings. Nothing
is sent anywhere. Try: switch channels and watch the knob labels turn red; turn a knob past the amp
value; tap the space bar four times in time and watch Delay Time follow.

One or a few pedals: `make pedals PEDALS="amp delay"`.

## 3. Play the real amp through the N8 console (N8 only)

This uses the bridge's serial console, the same one as in [parameter-console.md](parameter-console.md).
No DIN wiring and no second board.

1. Close `make monitor-bridge` and anything else that uses the N8's port (only one program can open it).
2. Close BOSS TONE STUDIO on the phone. Switch on the amp and wait for the N8's LED to turn green.
3. Start the pedals on the N8's CH343 port:

   ```sh
   make pedals VIA=console PORT=/dev/cu.usbmodem5ABA0081091 PEDALS="amp channel"
   ```

4. The labels fill in with the amp's values within a few seconds (the console reads them one by one).
5. Play and turn the sliders. The log at the bottom shows each write. Quit by closing the window.

## 4. Through the C6-Zero, like a real pedal on DIN

With the Zero flashed and wired to the bridge (see README, "Testing without DIN parts"), the same
messages go into the bridge's DIN IN as raw MIDI. This is the path the hardware pedals will use.

```sh
make pedals VIA=peer PORT=/dev/cu.usbmodemXXXX PEDALS=all
```

`--send cc` sends plain CC/PC instead of KATANA SysEx. Today's bridge passes it to the amp untouched,
which answers an open question: does the amp itself react to any CC or Program Change?

```sh
.venv/bin/python tools/pedals/run_pedals.py --via peer --port /dev/cu.usbmodemXXXX --send cc channel
```

## Saving a channel

Pedal changes edit the active channel only; switching channel throws them away. **Save** on the channel
switcher writes the edits into the lit channel (A1-B3; Panel cannot be saved), like Write in BOSS TONE
STUDIO. It overwrites what was stored there, so try it first on a channel you don't mind losing. The
command (`DT1 7F 00 01 04 = 00 <channel>`) comes from the original Katana and has not yet been tried on the
AIR EX: after Save, switch to another channel and back, and check that the edits are still there.

## Text mode and scripts

`--text` opens no window: type commands such as `amp.gain 80`, `amp.type Crunch`, `b`, `tap 4 500`,
`show`. `--script file.txt` runs a file of such commands, for repeatable tests. `help` lists them.

```sh
.venv/bin/python tools/pedals/run_pedals.py --via sim --text amp delay
```

## Options

| Option | What |
|---|---|
| `--via sim \| console \| peer \| midi` | No hardware, the N8 console, the C6-Zero, or a USB-MIDI interface on real DIN |
| `--port` | Serial port, or part of the MIDI interface's name for `midi` |
| `--send dt1 \| cc` | Translate to KATANA SysEx here (default), or send plain CC/PC to the bridge |
| `--hidden-amps` | Amp pedal: also offer the 21 hidden amp types (the sweep says the AIR EX may refuse them) |
| `--no-pickup` | Knobs send right away, even when the amp has another value |
| `--interval 0.015` | Seconds between sends per knob |
| `-v` | Log every CC/PC and amp report |

## Tests

```sh
.venv/bin/python -m pytest tools/pedals -q
```

These run without hardware (also in CI): scaling, the 14-bit delay time, per-type MOD/FX knobs,
pickup, rate limit, tap tempo, console log parsing, SysEx frames, and a full run against the simulated amp.
