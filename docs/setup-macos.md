# From scratch on macOS

Every command below is typed in Terminal. Lines starting with `#` are comments.

## 1. Install the tools (once)

```sh
# Homebrew, if `brew --version` says "command not found": see https://brew.sh
brew install cmake ninja dfu-util python3 git

# ESP-IDF v6.1.1 into ~/esp/esp-idf (about 2 GB, takes a while)
mkdir -p ~/esp
cd ~/esp
git clone -b v6.1.1 --recursive https://github.com/espressif/esp-idf.git
cd ~/esp/esp-idf
./install.sh esp32c6
```

Make a short command for loading ESP-IDF into a terminal:

```sh
echo "alias get_idf='. \$HOME/esp/esp-idf/export.sh'" >> ~/.zshrc
source ~/.zshrc
```

## 2. Load ESP-IDF (every new Terminal window)

```sh
get_idf
idf.py --version          # should print ESP-IDF v6.1.1
```

`idf.py: command not found` means this step was skipped in the current window.

## 3. Get the code

```sh
cd ~/Projects/ble-midi-for-katana
git pull
```

## 4. Find which serial port is which board

Plug in one board at a time and compare:

```sh
ls /dev/cu.usbmodem*      # before plugging in
# plug in the board, then:
ls /dev/cu.usbmodem*      # the new entry (or entries) belong to that board
```

| Board | What macOS shows | Use it for |
|---|---|---|
| ESP32-C6-DEV-KIT-N8 (the bridge) | **Two** new ports from one USB-C cable: the CH343 USB-UART and the chip's own USB. Either one flashes; the bridge log appears on both | `-p` for flash and monitor |
| ESP32-C6-Zero (the test peer) | **One** new port | `-p` for flashing, and later `--serial` for the Python tools |

Write the names down, for example:

```sh
BRIDGE=/dev/cu.usbmodem5A7A0123451   # one of the N8's ports
PEER=/dev/cu.usbmodem1101            # the Zero's port
```

Shell variables only last for the current window; set them again in a new one.
If flashing a Zero fails to connect: hold its BOOT button, press and release RESET, release BOOT, and try again.

## 5. Build and flash the bridge (N8)

```sh
get_idf
cd ~/Projects/ble-midi-for-katana
idf.py set-target esp32c6            # once; it resets the build folder
idf.py build
idf.py -p $BRIDGE flash monitor      # Ctrl+] leaves the monitor
```

Then put the amp in pairing mode (hold its Bluetooth button until the light flashes fast) and close BOSS TONE STUDIO
on your phone. Within a few seconds the monitor shows:

```
I (...) ble: found amp, connecting
I (...) ble: link encrypted, discovering BLE-MIDI service
I (...) ble: BLE-MIDI link ready (MTU ...)
I (...) bridge: Identity reply: manufacturer 41 family .... model .... version ........
```

Note the Identity reply line: it holds the AIR EX's model ID.

## 6. Build and flash the test peer (Zero)

In a second Terminal window:

```sh
get_idf
cd ~/Projects/ble-midi-for-katana/test_peer
idf.py set-target esp32c6            # once
idf.py build
idf.py -p $PEER flash                # no monitor: this port carries raw MIDI, not text
```

Wire the boards (each still on its own USB cable, nothing else between them):

```
Zero GPIO21  ->  N8 GPIO20
N8 GPIO21    ->  Zero GPIO20
Zero GND     --  N8 GND
```

## 7. Talk to the amp from the Mac

Use a separate Python environment for the test tools, in a third window (no `get_idf` needed):

```sh
cd ~/Projects/ble-midi-for-katana
python3 -m venv .venv                # once
source .venv/bin/activate            # every new window
pip install -r tools/hil/requirements.txt   # once

python tools/hil/midi_probe.py --list
python tools/hil/midi_probe.py --serial $PEER identity
python tools/hil/midi_probe.py --serial $PEER channel 4         # switch to B1
python tools/hil/midi_probe.py --serial $PEER read 60000051 1   # read the amp type
KB_SERIAL=$PEER pytest tools/hil -v
```

Keep the bridge's monitor open in its own window to watch what goes over Bluetooth. Close the monitor on the
Zero's port (and any other program using it) before running the Python tools.
