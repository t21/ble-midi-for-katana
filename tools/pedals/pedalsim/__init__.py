"""Pedal prototypes on the computer.

Layers, the same split the hardware will have:

  pedals.py     what each pedal has (knobs, switches) and which CC/PC it sends  -> pedal firmware tables
  controls.py   knob pickup, rate limit, footswitch LEDs, tap tempo             -> shared pedal core
  ccmap.py      CC/PC <-> KATANA parameter, scaling                            -> bridge mapping layer
  transports.py how the parameter writes reach the amp today                   -> (prototype only)
  board.py      wires them together; ui_tk.py / ui_text.py drive it
"""
