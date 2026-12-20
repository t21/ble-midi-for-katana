# From scratch on macOS (Docker)

The firmware is built inside Espressif's Docker image (`espressif/idf:v6.1.1`), so ESP-IDF and its compilers never
touch your Mac. Docker Desktop on macOS cannot pass USB serial ports into a container, so flashing and the serial
monitor run on the Mac, using a small Python environment inside the project folder (`.venv`). Delete the project
folder (and `uv cache clean`) and everything is gone.

Every command is typed in Terminal, in the project folder. Lines starting with `#` are comments.

## 1. Install (once)

1. Install [Docker Desktop for Mac](https://www.docker.com/products/docker-desktop/) and start it.
2. Install [uv](https://docs.astral.sh/uv/), a small tool that gives the project its own Python 3.13
   (kept in uv's cache, separate from any Python already on the Mac):

```sh
brew install uv
```

3. Get the code and set up the project's Python tools:

```sh
cd ~/Projects/ble-midi-for-katana
git pull
make venv                    # creates ./.venv (Python 3.13) with esptool, the serial monitor and the test tools
docker pull espressif/idf:v6.1.1
```

## 2. Build both firmwares

```sh
make build
```

The first build takes several minutes; later ones are quicker. Results land in `build/` (bridge) and
`test_peer/build/` (test peer).

## 3. Find which serial port is which board

Plug in one board at a time and compare:

```sh
make ports                   # before plugging in
# plug in the board, then:
make ports                   # the new entry (or entries) belong to that board
```

| Board | What macOS shows | Use it for |
|---|---|---|
| ESP32-C6-DEV-KIT-N8 (the bridge) | **Two** new ports from one USB-C cable: the CH343 USB-UART and the chip's own USB. Either one flashes; the bridge log appears on both | `PORT=` for `flash-bridge` and `monitor-bridge` |
| ESP32-C6-Zero (the test peer) | **One** new port | `PORT=` for `flash-peer` and `hil`, and `--serial` for the probe tool |

Keep them in variables for the current Terminal window (use your own names):

```sh
BRIDGE=/dev/cu.usbmodem5A7A0123451
PEER=/dev/cu.usbmodem1101
```

If a Zero will not connect for flashing: hold BOOT, press and release RESET, release BOOT, then try again.

## 4. Flash and watch the bridge (N8)

```sh
make flash-bridge PORT=$BRIDGE
make monitor-bridge PORT=$BRIDGE      # Ctrl+] leaves the monitor
```

Put the amp in pairing mode (hold its Bluetooth button until the light flashes fast) and close BOSS TONE STUDIO on
your phone. Within a few seconds the monitor shows:

```
I (...) ble: found amp, connecting
I (...) ble: link encrypted, discovering BLE-MIDI service
I (...) ble: BLE-MIDI link ready (MTU ...)
I (...) bridge: Identity reply: manufacturer 41 family .... model .... version ........
```

Then turn a knob on the amp: each step shows up as a line like `amp DT1 60 00 00 52 = 3B (1 bytes)`.

## 5. Flash the test peer (Zero) and wire it

```sh
make flash-peer PORT=$PEER            # no monitor: this port carries raw MIDI, not text
```

Wire the boards (each still on its own USB cable, nothing else between them):

```
Zero GPIO21  ->  N8 GPIO20
N8 GPIO21    ->  Zero GPIO20
Zero GND     --  N8 GND
```

## 6. Talk to the amp from the Mac

Keep the bridge monitor running in one window. In another:

```sh
source .venv/bin/activate             # every new window
python tools/hil/midi_probe.py --serial $PEER identity
python tools/hil/midi_probe.py --serial $PEER channel 4         # switch to B1
python tools/hil/midi_probe.py --serial $PEER read 60000051 1   # read the amp type
make hil PORT=$PEER                   # the automated tests
```

## Other useful commands

| Command | What it does |
|---|---|
| `make menuconfig` | Change pins, model ID and options (opens a text menu inside Docker) |
| `make erase-bridge PORT=$BRIDGE` | Wipe the bridge, including the stored pairing with the amp |
| `make merged` | Single-file images for the browser flasher (below) |
| `make clean` | Delete the build folders |

## Alternative: flash from the browser

`make merged` writes `build/bridge-merged.bin` and `test_peer/build/peer-merged.bin`. Open
[ESP Tool in the browser](https://espressif.github.io/esptool-js/) in Chrome or Edge, click Connect, pick the
board's port, set the flash address to `0x0`, choose the file and click Program. This replaces `make flash-*`;
building still needs Docker.

## Appendix: native ESP-IDF install (optional)

Only if you later want `idf.py` directly on the Mac, for example for JTAG debugging:

```sh
brew install cmake ninja dfu-util python3 git
mkdir -p ~/esp && cd ~/esp
git clone -b v6.1.1 --recursive https://github.com/espressif/esp-idf.git
cd ~/esp/esp-idf && ./install.sh esp32c6
echo "alias get_idf='. \$HOME/esp/esp-idf/export.sh'" >> ~/.zshrc && source ~/.zshrc

# in each new window:
get_idf
cd ~/Projects/ble-midi-for-katana && idf.py -p $BRIDGE build flash monitor
```

It installs into `~/esp` and `~/.espressif`; deleting those two folders removes it.
