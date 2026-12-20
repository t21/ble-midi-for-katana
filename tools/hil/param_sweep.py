#!/usr/bin/env python3
"""Run the bridge's `sweep` console command and save the results.

The bridge reads every KATANA parameter (or those whose name contains FILTER), changes it by one
step, reads it back and restores it. This script sends the command over the N8's serial port
(the CH343 one, where the console listens) and writes:

  results/param-sweep-<time>.csv   one row per parameter
  results/param-sweep-<time>.log   everything the bridge printed

Usage (from the repository root, with the amp on and BOSS TONE STUDIO closed):
  .venv/bin/python tools/hil/param_sweep.py --port /dev/cu.usbmodemXXXX [--filter reverb]
"""
import argparse
import datetime
import pathlib
import re
import sys
import time

import serial

SWEEP = re.compile(r"SWEEP,(.*)$")


def open_port(port):
    s = serial.Serial()
    s.port = port
    s.baudrate = 115200
    s.timeout = 0.2
    s.dtr = False  # do not reset the board when opening the port
    s.rts = False
    s.open()
    return s


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", required=True, help="the N8's CH343 serial port")
    ap.add_argument("--filter", default="", help="only parameters whose name contains this")
    ap.add_argument("--timeout", type=float, default=3600, help="give up after this many seconds")
    a = ap.parse_args()

    out = pathlib.Path("results")
    out.mkdir(exist_ok=True)
    stamp = datetime.datetime.now().strftime("%Y%m%d-%H%M%S")
    csv_path = out / f"param-sweep-{stamp}.csv"
    log_path = out / f"param-sweep-{stamp}.log"

    s = open_port(a.port)
    log = log_path.open("w")
    rows = []
    buf = b""
    start = time.time()
    # Opening the port can restart the board. Send the command once the bridge has read the
    # amp's patch, or after 8 s of quiet if the board kept running and is already connected.
    send_at = start + 8
    sent = False
    done = None
    print(f"waiting for the bridge on {a.port} ...")
    while time.time() - start < a.timeout and done is None:
        if send_at and time.time() >= send_at:
            s.write(f"\r\nsweep {a.filter}\r\n".encode())
            send_at = 0.0
            sent = True
        chunk = s.read(4096)
        if not chunk:
            continue
        buf += chunk
        *lines, buf = buf.split(b"\n")
        for raw in lines:
            line = raw.decode(errors="replace").rstrip("\r")
            log.write(line + "\n")
            m = SWEEP.search(line)
            if not sent and ("boot:" in line or "scanning for" in line):
                send_at = 0.0  # the board restarted: wait for the amp connection
            if not sent and "blocks received" in line:
                send_at = time.time() + 1
            if "SWEEP DONE" in line:
                done = line[line.index("SWEEP DONE"):]
            elif m and not m.group(1).startswith("name,"):
                rows.append(m.group(1))
                fields = m.group(1).split(",")
                print(f"{len(rows):4d}  {fields[0]:40s} {fields[-1]}")
            elif "not connected to the amp" in line and not rows:
                print("the bridge is not connected to the amp yet; retrying in 5 s")
                send_at = time.time() + 5
    log.close()
    s.close()

    with csv_path.open("w") as f:
        f.write("name,address,size,mk1,original,test,read_back,restored,result\n")
        f.write("".join(r + "\n" for r in rows))
    print(done or "sweep did not finish (timeout)")
    print(f"results: {csv_path}\nlog:     {log_path}")
    return 0 if done else 1


if __name__ == "__main__":
    sys.exit(main())
