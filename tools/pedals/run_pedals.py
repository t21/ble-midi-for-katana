#!/usr/bin/env python3
"""Play prototype pedals on the computer, talking to the KATANA through the bridge.

Examples (from the repository root):
  .venv/bin/python tools/pedals/run_pedals.py --via sim amp delay                 # no hardware
  .venv/bin/python tools/pedals/run_pedals.py --via console --port $BRIDGE amp    # N8 only
  .venv/bin/python tools/pedals/run_pedals.py --via peer --port $PEER all         # through the C6-Zero
  .venv/bin/python tools/pedals/run_pedals.py --via sim --text amp                # no window, type commands

Pedals: amp, channel, boost, delay, reverb, eq, gate, solo, volume, modfx, or all.
"""
import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from pedalsim import pedals as P  # noqa: E402
from pedalsim.board import Board  # noqa: E402
from pedalsim.transports import open_transport  # noqa: E402


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("pedals", nargs="+", help="amp channel boost delay reverb eq gate solo volume modfx, or all")
    ap.add_argument("--via", choices=["sim", "console", "peer", "midi"], default="sim",
                    help="sim: no hardware; console: N8 serial console; peer: C6-Zero; midi: USB-MIDI interface")
    ap.add_argument("--port", help="serial port (console, peer) or part of the MIDI port name (midi)")
    ap.add_argument("--send", choices=["dt1", "cc"], default="dt1",
                    help="dt1: translate to KATANA SysEx here (default); cc: send plain CC/PC to the bridge")
    ap.add_argument("--model", choices=["ex", "air"], default="ex", help="KATANA-AIR EX (default) or original AIR")
    ap.add_argument("--hidden-amps", action="store_true", help="amp pedal: also offer the 21 hidden amp types")
    ap.add_argument("--no-pickup", action="store_true", help="knobs send right away, even after a channel change")
    ap.add_argument("--interval", type=float, default=0.015, help="seconds between sends per knob (default 0.015)")
    ap.add_argument("--text", action="store_true", help="no window: type commands")
    ap.add_argument("--script", help="text mode: run the commands in this file, then exit")
    ap.add_argument("-v", "--verbose", action="store_true", help="log every CC/PC and amp report")
    a = ap.parse_args(argv)

    names = list(P.ALL) if a.pedals == ["all"] else a.pedals
    bad = [n for n in names if n not in P.ALL]
    if bad:
        ap.error(f"unknown pedal {', '.join(bad)}; choose from {', '.join(P.ALL)} or all")
    if a.send == "cc" and a.via in ("sim", "console"):
        ap.error("--send cc needs --via peer or --via midi")
    pedals = [P.amp(a.hidden_amps) if n == "amp" else P.ALL[n]() for n in names]
    for p in pedals:
        for k in p.knobs():
            k.interval = a.interval
            k.pickup = k.pickup and not a.no_pickup

    use_text = a.text or a.script
    if not use_text:
        try:
            from pedalsim.ui_tk import TkUI
        except ImportError:
            sys.exit("This Python has no tkinter. Rebuild the project venv with uv's own Python:\n"
                     "  rm -rf .venv && make venv\n"
                     "or use --text.")

    t = open_transport(a.via, a.port, a.model)
    board = Board(pedals, t, send=a.send, verbose=a.verbose or bool(use_text))
    try:
        if use_text:
            from pedalsim.ui_text import TextUI

            lines = open(a.script).read().splitlines() if a.script else None
            TextUI(board).loop(lines)
        else:
            ui = TkUI(board)
            ui.run(f"via {a.via}{' ' + a.port if a.port else ''}, sending {a.send}"
                   f"{'' if a.no_pickup else ', knobs with pickup (red = turn past the amp value)'}")
    finally:
        t.close()


if __name__ == "__main__":
    main()
