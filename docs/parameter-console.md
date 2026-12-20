# Trying amp parameters from the bridge console

The bridge (N8) has a small command line on its serial port. With it you can read and write any
KATANA patch parameter by name, one at a time, and hear what it does. You need only the N8 and
the amp: no DIN wiring and no second board.

The parameter names come from the community Katana map in
[`docs/data/katana-tsl-map-1.0.0.csv`](data/katana-tsl-map-1.0.0.csv) (913 parameters). They
are the names BOSS TONE STUDIO uses in liveset files.

## 1. Flash and open the console

Run these in the project folder on the Mac:

```sh
git pull
make build
make flash-bridge PORT=$BRIDGE
make monitor-bridge PORT=$BRIDGE
```

Use the N8 port whose name contains the CH343 serial number (on your Mac `/dev/cu.usbmodem5A7A0123451`).
The command line listens only on that port. The bridge log also shows up on the other port, but typing
there does nothing.

Close BOSS TONE STUDIO on your phone, then switch on the amp. Wait for:

```
I (...) bridge: patch "...": 19 of 19 blocks received. Type 'list <text>' to see values.
```

Press Enter once: the prompt `katana>` appears. Log lines can scroll through the prompt; just keep typing.

## 2. Commands

| Command | Example | What it does |
|---|---|---|
| `help` | `help` | Lists the commands |
| `list <text>` | `list reverb` | Every parameter whose name contains the text, its address and the value last read from the amp |
| `get <name>` | `get preamp_a_presence` | Reads one parameter from the amp |
| `set <name> <value>` | `set preamp_a_presence 80` | Writes one parameter, then reads it back to check the amp took it |
| `channel <0-6>` | `channel 4` | Selects Panel (0), A1-A3 (1-3) or B1-B3 (4-6) |
| `patch` | `patch` | Reads the whole active patch again |
| `read <address> <size>` | `read 60000057 1` | Raw read request, address as 8 hex digits |
| `write <address> <bytes>` | `write 60000057 50` | Raw write, data bytes in hex |
| `sweep [text]` | `sweep reverb` | For every parameter (or those matching the text): read it, change it by one step (down if up is refused), read it back, restore it. One CSV line each |

Values are decimal (`80`) or hex with `0x` (`0x50`). Parameters marked `[not on MkI]` were not
supported by the original Katana; the AIR may still have them.

## 3. Testing one parameter

For each parameter on the checklist in the plan doc:

1. `get <name>` and note the value. That is the amp's current setting, so you can put it back.
2. Play and `set <name> <new value>`. Listen for the change.
3. `set <name> <old value>` to undo it.
4. Mark the result: works, no answer from the amp, or answered but no audible change.

Changes edit the active channel only and are not saved. Switching channel (on the amp or with
`channel`) throws them away, and the bridge reads the new channel's patch.

## Typical value ranges

| Kind | Range |
|---|---|
| On/off switches (`..._on_off`, `..._sw`) | 0 = off, 1 = on |
| Levels, tone controls, mix | 0-100 |
| Gain, drive | 0-120 |
| EQ gains (`eq_..._gain`) | 0-40, where 20 = 0 dB |
| Delay time | 1-2000 ms |
| Types | see `docs/plan.md` and the type lists in BeFeast/katana-air-studio |

## Testing all parameters automatically

`tools/hil/param_sweep.py` runs `sweep` for you and saves the results. Close `make monitor-bridge`
first (only one program can use the port), then:

```sh
.venv/bin/python tools/hil/param_sweep.py --port $BRIDGE
```

It takes about 10 minutes for all 913 parameters and writes `results/param-sweep-<time>.csv`
(one row per parameter: original value, test value, value read back, value after restoring, result)
and the full log next to it. Results: `works` (the amp took the new value and the old one back),
`no_answer` (the amp did not answer a read), `not_accepted` (it answered but kept its value, one step up and one step down),
`restore_failed` (check that parameter by hand).

Each value changes by one step for well under a second, so the sound barely moves. Keep the amp's
MASTER low anyway: a few parameters (amp type, effect types) switch to a different sound for that moment.
