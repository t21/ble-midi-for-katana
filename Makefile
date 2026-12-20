# Build in Docker, flash and monitor from the host.
#
#   make venv                       # once: Python tools in ./.venv (esptool, monitor, test tools)
#   make build                      # both firmwares, inside espressif/idf
#   make ports                      # list USB serial ports
#   make flash-bridge PORT=/dev/cu.usbmodemXXXX
#   make monitor-bridge PORT=/dev/cu.usbmodemXXXX
#   make flash-peer PORT=/dev/cu.usbmodemYYYY
#   make pedals                     # prototype pedals in a window (VIA=sim|console|peer, PORT=, PEDALS=)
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

.PHONY: pedals help venv build build-bridge build-peer menuconfig merged ports \
        flash-bridge flash-peer monitor-bridge erase-bridge hil link-tests clean need-port

help:
	@sed -n '2,11p' Makefile | sed 's/^# \{0,1\}//'

# ---------- host Python tools ----------

# Python for the host tools. uv (brew install uv) fetches its own Python $(VENV_PYTHON) into its cache,
# so a too-new or broken system/Homebrew Python does not matter. Without uv: make venv PYTHON=python3.13
VENV_PYTHON ?= 3.13
PYTHON      ?=
PY_PKGS     := esptool esp-idf-monitor -r tools/hil/requirements.txt
STAMP       := $(VENV)/.installed

$(STAMP):
	@rm -rf $(VENV)
	@if [ -n "$(PYTHON)" ]; then \
	  $(PYTHON) -m venv $(VENV) && \
	  $(PY) -m pip install --upgrade pip && \
	  $(PY) -m pip install --only-binary cryptography $(PY_PKGS); \
	elif command -v uv >/dev/null 2>&1; then \
	  uv venv --managed-python --python $(VENV_PYTHON) $(VENV) && \
	  uv pip install --python $(PY) --only-binary cryptography $(PY_PKGS); \
	else \
	  echo "uv not found. Install it with:  brew install uv   then run make venv again."; \
	  echo "(Or use a Python 3.10-3.13 you already have:  make venv PYTHON=python3.13)"; \
	  exit 1; \
	fi
	@touch $(STAMP)
	@echo "Python tools ready in $(VENV)"

$(PY): $(STAMP)

venv: $(STAMP)

# ---------- build (Docker) ----------

build: build-bridge build-peer

# sdkconfig keeps old option values even when the defaults change. Regenerate it when the
# defaults are newer (this drops menuconfig changes; put lasting ones in sdkconfig.defaults).
build-bridge:
	@if [ -f sdkconfig ] && { [ main/Kconfig.projbuild -nt sdkconfig ] || [ sdkconfig.defaults -nt sdkconfig ]; }; then \
	  echo "Options changed upstream: regenerating sdkconfig"; rm -f sdkconfig; fi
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

flash-bridge: need-port $(STAMP)
	cd build && ../$(PY) -m esptool --chip esp32c6 -p $(PORT) -b $(BAUD) write-flash @flash_args

monitor-bridge: need-port $(STAMP)
	$(PY) -m esp_idf_monitor -p $(PORT) -d build/$(BRIDGE_APP).elf

erase-bridge: need-port $(STAMP)
	$(PY) -m esptool --chip esp32c6 -p $(PORT) erase-flash

# The peer's USB port carries raw MIDI, so there is no monitor target for it.
flash-peer: need-port $(STAMP)
	cd $(PEER_DIR)/build && ../../$(PY) -m esptool --chip esp32c6 -p $(PORT) -b $(BAUD) write-flash @flash_args

# Hardware-in-the-loop tests through the test peer
hil: need-port $(STAMP)
	KB_SERIAL=$(PORT) $(PY) -m pytest tools/hil -v

# Bridge <-> amp connection and LED tests on the N8's console port (docs/connection-tests.md).
# Add MANUAL=1 for the amp off/on tests, REPAIR=1 for the forget-and-pair-again test.
link-tests: need-port $(STAMP)
	KB_CONSOLE=$(PORT) KB_MANUAL=$(MANUAL) KB_ALLOW_REPAIR=$(REPAIR) $(PY) -m pytest tools/hil/test_link_hil.py -v -s

# Prototype pedals on the computer (tools/pedals, docs/pedal-prototypes.md)
VIA    ?= sim
PEDALS ?= all
pedals: $(STAMP)
	$(PY) tools/pedals/run_pedals.py --via $(VIA) $(if $(PORT),--port $(PORT)) $(PEDALS)

clean:
	rm -rf build $(PEER_DIR)/build build-host
