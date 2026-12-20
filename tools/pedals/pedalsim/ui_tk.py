"""A window with the pedals side by side: sliders for pots, buttons with LEDs for footswitches."""
import time
import tkinter as tk

from .controls import ActionButton, ChannelSwitches, Footswitch, Knob, PageSwitch, TapTempo

LED_ON, LED_OFF, LED_UNKNOWN = "#2ecc40", "#333333", "#777777"


class TkUI:
    def __init__(self, board, title="KATANA pedal prototypes"):
        self.b = board
        self.root = tk.Tk()
        self.root.title(title)
        self.refreshers = []
        row = tk.Frame(self.root)
        row.pack(side="top", fill="both", padx=6, pady=6)
        for p in board.pedals:
            self.pedal_frame(row, p).pack(side="left", fill="y", padx=4, anchor="n")
        self.status = tk.Label(self.root, anchor="w", fg="#555")
        self.status.pack(side="top", fill="x", padx=8)
        self.logbox = tk.Text(self.root, height=8, width=110, state="disabled", font=("Menlo", 11))
        self.logbox.pack(side="top", fill="both", expand=True, padx=6, pady=(0, 6))
        board.log = self.log
        self.root.bind("<Key>", self.on_key)

    # ---- building ----------------------------------------------------------------------------
    def pedal_frame(self, parent, p):
        f = tk.LabelFrame(parent, text=p.title, padx=6, pady=4)
        for c in p.controls:
            if isinstance(c, Knob):
                self.knob(f, c)
            elif isinstance(c, (Footswitch, PageSwitch, TapTempo, ActionButton)):
                self.switch(f, c)
            elif isinstance(c, ChannelSwitches):
                self.channels(f, c)
        if p.note:
            tk.Label(f, text=p.note, fg="#666", wraplength=190, justify="left").pack(anchor="w", pady=(6, 0))
        return f

    def knob(self, parent, k):
        box = tk.Frame(parent)
        box.pack(anchor="w", fill="x")
        top = tk.Frame(box)
        top.pack(fill="x")
        name = tk.Label(top, anchor="w")
        name.pack(side="left")
        amp = tk.Label(top, anchor="e", fg="#777")
        amp.pack(side="right")
        scale = tk.Scale(box, from_=k.lo, to=k.hi, orient="horizontal", length=200, showvalue=False,
                         command=lambda v: self.slide(k, v))
        scale.set(k.pos)
        scale.pack(anchor="w")

        def refresh():
            page = f" ({k.page})" if k.page else ""
            picked = k.is_picked_up()
            name.config(text=f"{k.label}{page}: {self.b.amp_units(k)}", fg="black" if picked else "#c0392b")
            amp.config(text=f"amp {self.b.amp_units_of(k)}", fg="#777" if picked else "#c0392b")
            if k.options and int(scale.get()) != k.pos:  # a rotary switch follows the amp
                scale.set(k.pos)
        self.refreshers.append(refresh)

    def switch(self, parent, c):
        box = tk.Frame(parent)
        box.pack(anchor="w", pady=2)
        led = tk.Canvas(box, width=16, height=16, highlightthickness=0)
        dot = led.create_oval(2, 2, 14, 14, fill=LED_UNKNOWN)
        key = "space" if c.key == "space" else c.key
        btn = tk.Button(box, text=f"{c.label}  [{key}]" if key else c.label, width=14, command=lambda: self.press(c))
        btn.pack(side="left")
        if isinstance(c, Footswitch):
            led.pack(side="left", padx=4)
            self.refreshers.append(lambda: led.itemconfig(
                dot, fill={None: LED_UNKNOWN, True: LED_ON, False: LED_OFF}[c.led]))
        elif isinstance(c, PageSwitch):
            self.refreshers.append(lambda: btn.config(text=f"{c.label}: {c.page}  [{key}]"))

    def channels(self, parent, c):
        for i, n in enumerate(c.names):
            box = tk.Frame(parent)
            box.pack(anchor="w", pady=1)
            led = tk.Canvas(box, width=16, height=16, highlightthickness=0)
            dot = led.create_oval(2, 2, 14, 14, fill=LED_UNKNOWN)
            tk.Button(box, text=f"{n}  [{c.keys[i]}]", width=10,
                      command=lambda i=i: self.b.output(c.press(i))).pack(side="left")
            led.pack(side="left", padx=4)
            self.refreshers.append(lambda dot=dot, led=led, i=i: led.itemconfig(
                dot, fill=LED_UNKNOWN if c.active is None else LED_ON if c.active == i else LED_OFF))

    # ---- running -----------------------------------------------------------------------------
    def slide(self, k, v):
        # Tk also calls this after scale.set(); a position the knob already has is not a turn
        if int(float(v)) != k.pos:
            self.b.output(k.move(int(float(v)), time.monotonic()))
            self.refresh()

    def press(self, c):
        self.b.output(c.press(time.monotonic()))
        self.refresh()

    def on_key(self, ev):
        if isinstance(ev.widget, tk.Text):
            return
        key = "space" if ev.keysym == "space" else ev.char
        for p in self.b.pedals:
            for c in p.controls:
                if isinstance(c, ChannelSwitches) and key in c.keys:
                    self.b.output(c.press(c.keys.index(key)))
                elif getattr(c, "key", None) == key and not isinstance(c, Knob):
                    self.press(c)

    def log(self, text):
        self.logbox.config(state="normal")
        self.logbox.insert("end", text + "\n")
        self.logbox.delete("1.0", "end-300l")
        self.logbox.see("end")
        self.logbox.config(state="disabled")

    def refresh(self):
        for r in self.refreshers:
            r()

    def loop(self):
        self.n = getattr(self, "n", 0) + 1
        if self.b.tick(time.monotonic()) or self.n % 20 == 0:
            self.refresh()
        self.root.after(5, self.loop)

    def run(self, status=""):
        self.status.config(text=status)
        self.refresh()
        self.root.after(5, self.loop)
        self.root.mainloop()
