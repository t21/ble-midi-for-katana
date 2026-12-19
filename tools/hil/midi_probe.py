#!/usr/bin/env python3
"""Talk to the amp through the bridge from the Mac.

Either through the C6-Zero test peer (USB serial, raw MIDI bytes):
  Mac --USB--> C6-Zero --wire--> bridge DIN IN  --BLE--> KATANA-AIR
  Mac <--USB-- C6-Zero <--wire-- bridge DIN OUT <--BLE--
or through a USB-MIDI interface wired to real DIN jacks (--port).

Examples:
  python midi_probe.py --list
  python midi_probe.py --serial /dev/cu.usbmodem1101 identity
  python midi_probe.py --serial /dev/cu.usbmodem1101 probe-model         # find the amp's Roland model ID
  python midi_probe.py --serial /dev/cu.usbmodem1101 editor-on
  python midi_probe.py --serial /dev/cu.usbmodem1101 channel 4          # B1
  python midi_probe.py --serial /dev/cu.usbmodem1101 read 60000051 1    # amp type
  python midi_probe.py --port "UM-ONE" monitor
"""
import argparse
import time

import katana_sysex as ks
from midi_transport import open_transport, wait_sysex


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--list", action="store_true", help="list serial and MIDI ports")
    ap.add_argument("--port", help="substring of a USB-MIDI interface name")
    ap.add_argument("--serial", help="serial port of the C6-Zero test peer")
    ap.add_argument("--model", default="00000050", help="Roland model ID, 8 hex digits")
    ap.add_argument("--timeout", type=float, default=3.0)
    ap.add_argument("cmd", nargs="?", choices=["identity", "probe-model", "editor-on", "channel", "read", "monitor"])
    ap.add_argument("args", nargs="*")
    a = ap.parse_args()

    if a.list or not a.cmd:
        try:
            from serial.tools import list_ports
            print("serial:", [p.device for p in list_ports.comports()])
        except ImportError:
            print("serial: pyserial not installed")
        try:
            import mido
            print("midi out:", mido.get_output_names())
            print("midi in: ", mido.get_input_names())
        except ImportError:
            print("midi: mido not installed")
        return

    model = tuple(bytes.fromhex(a.model))
    t = open_transport(a.port, a.serial)

    def send(body):
        print("tx F0", ks.hexs(body), "F7")
        t.send_sysex(body)

    if a.cmd == "identity":
        send(ks.identity_request())
        r = wait_sysex(t, a.timeout, lambda d: d[:1] == [0x7E])
        print("rx", ("F0 " + ks.hexs(r) + " F7") if r else "nothing (is the bridge connected to the amp?)")
        if r and len(r) >= 12:
            print(f"   model {r[7]:02X}{r[8]:02X}, family {r[5]:02X}{r[6]:02X}, version {ks.hexs(r[9:13])}")
    elif a.cmd == "probe-model":
        # Candidates: the original AIR, and IDs built from the AIR EX identity reply (family 0C 05).
        candidates = ["00000050", "0000050C", "00000C05", "0000000C", "00000005", "00000033"]
        found = None
        for c in candidates:
            m = tuple(bytes.fromhex(c))
            print(f"trying model {c}")
            send(ks.editor_mode(True, m))
            time.sleep(0.2)
            send(ks.rq1(ks.ADDR_CHANNEL, 2, m))
            r = wait_sysex(t, 1.0, lambda d: d[:1] == [ks.ROLAND], echo=None)
            p = ks.parse(r) if r else None
            if p:
                found = "".join(f"{b:02X}" for b in p["model"])
                print(f"  reply: model {found}, addr {ks.hexs(p['addr'])}, data {ks.hexs(p['data'])}")
                break
            print("  no reply")
        print(f"\nmodel ID: {found}  -> use --model {found}" if found else "\nno candidate answered; run 'monitor' and turn a knob on the amp")
    elif a.cmd == "editor-on":
        send(ks.editor_mode(True, model))
    elif a.cmd == "channel":
        send(ks.select_channel(int(a.args[0]), model))
    elif a.cmd == "read":
        send(ks.rq1(tuple(bytes.fromhex(a.args[0])), int(a.args[1]), model))
        r = wait_sysex(t, a.timeout, lambda d: d[:1] == [ks.ROLAND])
        p = ks.parse(r) if r else None
        print("rx", p if p else (ks.hexs(r) if r else "nothing"))
    elif a.cmd == "monitor":
        print("monitoring, Ctrl+C to stop")
        try:
            while True:
                for kind, data in t.poll():
                    print("rx", ("F0 " + ks.hexs(data) + " F7") if kind == "sysex" else ks.hexs(data))
                time.sleep(0.005)
        except KeyboardInterrupt:
            pass
    t.close()


if __name__ == "__main__":
    main()
