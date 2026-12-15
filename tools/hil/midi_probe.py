#!/usr/bin/env python3
"""Talk to the amp through the bridge from a PC with a USB-MIDI (5-pin DIN) interface.

  PC USB-MIDI OUT --DIN--> bridge DIN IN  --BLE--> KATANA-AIR
  PC USB-MIDI IN  <--DIN-- bridge DIN OUT <--BLE-- KATANA-AIR

Examples:
  python midi_probe.py --list
  python midi_probe.py --port "UM-ONE" identity
  python midi_probe.py --port "UM-ONE" editor-on
  python midi_probe.py --port "UM-ONE" channel 4          # B1
  python midi_probe.py --port "UM-ONE" read 60000051 1    # amp type
  python midi_probe.py --port "UM-ONE" monitor
"""
import argparse
import sys
import time

import mido

import katana_sysex as ks


def find_port(names, wanted):
    for n in names:
        if wanted.lower() in n.lower():
            return n
    sys.exit(f"no MIDI port matching {wanted!r}; have: {names}")


def wait_sysex(inp, timeout, predicate=lambda d: True):
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        for msg in inp.iter_pending():
            if msg.type == "sysex" and predicate(msg.data):
                return list(msg.data)
            if msg.type != "sysex":
                print("  rx", msg)
        time.sleep(0.005)
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--port", help="substring of the USB-MIDI interface name")
    ap.add_argument("--model", default="00000050", help="Roland model ID, 8 hex digits")
    ap.add_argument("--timeout", type=float, default=3.0)
    ap.add_argument("cmd", nargs="?", choices=["identity", "editor-on", "channel", "read", "monitor"])
    ap.add_argument("args", nargs="*")
    a = ap.parse_args()

    if a.list or not a.cmd:
        print("outputs:", mido.get_output_names())
        print("inputs: ", mido.get_input_names())
        return
    model = tuple(bytes.fromhex(a.model))
    out = mido.open_output(find_port(mido.get_output_names(), a.port))
    inp = mido.open_input(find_port(mido.get_input_names(), a.port))

    def send(data):
        print("tx F0", ks.hexs(data), "F7")
        out.send(mido.Message("sysex", data=data))

    if a.cmd == "identity":
        send(ks.identity_request())
        r = wait_sysex(inp, a.timeout, lambda d: list(d[:1]) == [0x7E])
        print("rx", ks.hexs(r) if r else "nothing (is the bridge connected to the amp?)")
    elif a.cmd == "editor-on":
        send(ks.editor_mode(True, model))
    elif a.cmd == "channel":
        send(ks.select_channel(int(a.args[0]), model))
    elif a.cmd == "read":
        addr = tuple(bytes.fromhex(a.args[0]))
        send(ks.rq1(addr, int(a.args[1]), model))
        r = wait_sysex(inp, a.timeout, lambda d: list(d[:1]) == [ks.ROLAND])
        p = ks.parse(r) if r else None
        print("rx", p if p else (ks.hexs(r) if r else "nothing"))
    elif a.cmd == "monitor":
        print("monitoring, Ctrl+C to stop")
        for msg in inp:
            print("rx", ("F0 " + ks.hexs(msg.data) + " F7") if msg.type == "sysex" else msg)


if __name__ == "__main__":
    main()
