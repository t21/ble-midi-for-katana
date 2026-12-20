#!/usr/bin/env python3
"""Send commands to the bridge's serial console and print what it answers.

Usage (from the repository root; the N8's CH343 port, monitor closed):
  .venv/bin/python tools/hil/console_cmd.py --port /dev/cu.usbmodemXXXX "get preamp_a_type" "set preamp_a_type 8"

Opening the port can restart the N8, so the script first waits until the bridge reports the
amp connection (or until the console answers a blank line, if the board kept running).
Each command's output is printed after a `>>> command` line.
"""
import argparse
import sys
import time

import serial


def read_for(s, seconds, stop=None):
    out = b""
    end = time.time() + seconds
    while time.time() < end:
        out += s.read(4096)
        if stop and stop in out:
            break
    return out.decode(errors="replace")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", required=True)
    ap.add_argument("--wait", type=float, default=90, help="seconds to wait for the amp connection")
    ap.add_argument("--settle", type=float, default=2.5, help="seconds to collect output per command")
    ap.add_argument("commands", nargs="+")
    a = ap.parse_args()

    s = serial.Serial()
    s.port, s.baudrate, s.timeout = a.port, 115200, 0.2
    s.dtr = s.rts = False
    s.open()

    # Wait for the bridge: either it restarted and reads the patch, or it is already up.
    seen = read_for(s, 6)
    if "boot:" in seen or "scanning for" in seen:
        seen += read_for(s, a.wait, stop=b"blocks received")
        if "blocks received" not in seen:
            print("the bridge did not connect to the amp in time", file=sys.stderr)
            return 1
        time.sleep(1)

    for cmd in a.commands:
        s.write(f"\r\n{cmd}\r\n".encode())
        print(f">>> {cmd}")
        for line in read_for(s, a.settle).splitlines():
            line = line.strip()
            if line and not line.startswith("katana>") and line != cmd:
                print(line)
    s.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
