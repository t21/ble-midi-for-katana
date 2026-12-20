# Connection and LED tests

These tests check that the bridge (N8) connects to the amp, that a lost link comes back on its own,
and that the status LED follows along. They run on your Mac against the real amp, through the N8's
serial console.

## What is tested

| Test | What happens | Passes when |
|---|---|---|
| `test_connected_and_green` | Reads `link` | Connected, encrypted, pairing stored, LED green |
| `test_amp_answers` | `get preamp_a_gain` | The amp answers with a value |
| `test_drop_and_resume[1..3]` | `link drop` closes the connection, three times | Red first, then scan, connect, patch read again, green within 30 s, using the stored pairing (no new pairing), and the amp answers again |
| `test_restart_reconnects_without_pairing` | `restart` restarts the N8 | Reconnects within 5 minutes without pairing again; prints how long it took |
| `test_amp_power_cycle` (manual) | You switch the amp off, then on | Red, then blue blink while the amp is off; green again within 90 s of switching it on |
| `test_amp_absent_keeps_scanning` (manual) | The amp stays off for a minute | Still blue blink, no green, no Bluetooth stack reset; reconnects afterwards |
| `test_forget_and_pair_again` (opt-in) | `link forget` deletes the stored pairing, then `link drop` | Pairs again by itself and ends green |

The LED state is read from the log: every change prints a line such as `I (470) led: scanning`.
The colours themselves are covered by the host tests (`test/host`) and by looking at the board once.
Red lasts 3 s and hides blue meanwhile, so after a quick reconnect the log shows red, then green.

## Before you start

1. Build and flash the firmware from this branch (from the repository root):
   ```sh
   make build
   make flash-bridge PORT=/dev/cu.usbmodem5ABA0081091
   ```
2. Close every serial monitor on the N8, and switch Bluetooth off on your phone and tablet.
   The amp accepts only one Bluetooth MIDI connection, and an iPad or iPhone that has used
   BOSS TONE STUDIO takes it back by itself whenever the N8 lets go, even for 2 seconds.
   If the N8 cannot find the amp and the amp's Bluetooth light is steady blue, another device holds it.
3. Switch the amp on, close to the N8, with MASTER low.

## Run the automatic tests (about 3 to 8 minutes)

```sh
make link-tests PORT=/dev/cu.usbmodem5ABA0081091
```

Opening the port restarts the N8, so the first test waits until the LED is green (up to 5 minutes).

## Run the tests that need you (adds about 4 minutes)

```sh
make link-tests PORT=/dev/cu.usbmodem5ABA0081091 MANUAL=1
```

Watch the terminal: it prints `>>> Switch the AMP OFF now` and `>>> Switch the AMP ON again now`
when it is your turn.

## Also test pairing from scratch (optional)

```sh
make link-tests PORT=/dev/cu.usbmodem5ABA0081091 REPAIR=1
```

This deletes the N8's stored pairing with the amp and lets it pair again. Only run it if you are
happy to re-pair; if the amp then refuses, delete the pairing on the amp side too.

## Results

Each run saves the full N8 log to `results/link-tests-<date>-<time>.log`. When a test fails, its message
shows the log lines that matter, and a disconnect reason in words (for example
`0x208 supervision timeout (the amp went away)`).

## Console commands used

| Command | What it does |
|---|---|
| `link` | One `LINK ...` line: connected, ready, encrypted, bonded, MTU, interval, LED state, counts of connects, drops and failed attempts, last disconnect reason |
| `link drop` | Closes the connection as if it was lost; the bridge reconnects by itself |
| `link forget` | Deletes the stored pairing with the amp |
| `restart` | Restarts the N8 |
