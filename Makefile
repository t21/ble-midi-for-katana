# Build in Docker, flash and monitor from the host.
#
#   make venv                       # once: Python tools in ./.venv (esptool, monitor, test tools)
#   make build                      # both firmwares, inside espressif/idf
#   make ports                      # list USB serial ports
#   make flash-bridge PORT=/dev/cu.usbmodemXXXX
#   make monitor-bridge PORT=/dev/cu.usbmodemXXXX
#   make flash-peer PORT=/dev/cu.usbmodemYYYY
#
# Only Docker and python3 are needed on the computer. See docs/setup-macos.md.

IDF_IMAGE ?= espressif/idf:v6.1.1
PORT      ?=
BAUD      ?= 460800
VENV      := .venv
PY        := $(VENV)/bin/python

BRIDGE_DIR := .
PEER_DIR   := test_peer
BRIDGE_APP := ble_midi_for_katana
PEER_APP   := katana_test_peer

DOCKER_RUN = docker run --rm -v "$(CURDIR)":/project -e IDF_GIT_SAFE_DIR=/project $(IDF_IMAGE)
DOCKER_IT  = docker run --rm -it -v "$(CURDIR)":/project -e IDF_GIT_SAFE_DIR=/project $(IDF_IMAGE)

.PHONY: help venv build build-bridge build-peer menuconfig merged ports \
        flash-bridge flash-peer monitor-bridge erase-bridge hil clean need-port

help:
	@sed -n '2,11p' Makefile | sed 's/^# \{0,1\}//'

# ---------- host Python tools ----------

$(PY):
	python3 -m venv $(VENV)
	$(PY) -m pip install --upgrade pip
	$(PY) -m pip install esptool esp-idf-monitor -r tools/hil/requirements.txt

venv: $(PY)

# ---------- build (Docker) ----------

build: build-bridge build-peer

build-bridge:
	$(DOCKER_RUN) sh -c 'cd /project/$(BRIDGE_DIR) && idf.py build'

build-peer:
	$(DOCKER_RUN) sh -c 'cd /project/$(PEER_DIR) && idf.py build'

menuconfig:
	$(DOCKER_IT) sh -c 'cd /project/$(BRIDGE_DIR) && idf.py menuconfig'

# Single-file images for the browser flasher (https://espressif.github.io/esptool-js/, offset 0x0)
merged: build
	$(DOCKER_RUN) sh -c 'cd /project/build && python -m esptool --chip esp32c6 merge-bin -o bridge-merged.bin @flash_args'
	$(DOCKER_RUN) sh -c 'cd /project/$(PEER_DIR)/build && python -m esptool --chip esp32c6 merge-bin -o peer-merged.bin @flash_args'
	@echo "build/bridge-merged.bin and $(PEER_DIR)/build/peer-merged.bin are ready"

# ---------- flash / monitor (host) ----------

need-port:
	@if [ -z "$(PORT)" ]; then echo "Give the port: make $(MAKECMDGOALS) PORT=/dev/cu.usbmodemXXXX  (see: make ports)"; exit 1; fi

ports:
	@ls /dev/cu.usbmodem* /dev/cu.usbserial* /dev/cu.wchusbserial* 2>/dev/null || echo "no USB serial ports found"

flash-bridge: need-port $(PY)
	cd build && ../$(PY) -m esptool --chip esp32c6 -p $(PORT) -b $(BAUD) write-flash @flash_args

monitor-bridge: need-port $(PY)
	$(PY) -m esp_idf_monitor -p $(PORT) -d build/$(BRIDGE_APP).elf

erase-bridge: need-port $(PY)
	$(PY) -m esptool --chip esp32c6 -p $(PORT) erase-flash

# The peer's USB port carries raw MIDI, so there is no monitor target for it.
flash-peer: need-port $(PY)
	cd $(PEER_DIR)/build && ../../$(PY) -m esptool --chip esp32c6 -p $(PORT) -b $(BAUD) write-flash @flash_args

# Hardware-in-the-loop tests through the test peer
hil: need-port $(PY)
	KB_SERIAL=$(PORT) $(PY) -m pytest tools/hil -v

clean:
	rm -rf build $(PEER_DIR)/build build-host
