# Hardware: ESP32-C6 + 5-pin DIN MIDI

## Parts (first prototype)

| Part | Notes | Approx. price |
|---|---|---|
| ESP32-C6-DevKitC-1 (N8) | Espressif board, USB-C power + flashing | $9-12 |
| 2 x 5-pin DIN female jacks (PCB or panel) | MIDI IN and MIDI OUT | $2-4 |
| H11L1 or 6N138 optocoupler | MIDI IN isolation. H11L1 is simplest at 3.3 V | $1-2 |
| 1N4148 diode, resistors 220 R, 470 R (or 4.7k pull-up), 33 R, 10 R | per MIDI 1.0 3.3 V spec | <$1 |
| Breadboard or perfboard, jumpers | | $5 |

Ready-made alternative: a 3.3 V-compatible MIDI breakout (e.g. Adafruit MIDI FeatherWing, SparkFun MIDI breakout) wired to the two GPIOs. Check that the board's opto output can be pulled up to 3.3 V.

## Wiring (defaults in `idf.py menuconfig` -> Katana BLE MIDI bridge)

MIDI IN (DIN -> ESP32-C6, isolated):

```
DIN pin 4 --[220R]--+--> opto LED anode
                    |
                 1N4148 (reverse, across LED)
DIN pin 5 ----------+--> opto LED cathode
DIN pin 2: not connected on MIDI IN

H11L1: VCC = 3.3 V, GND = GND, output (open collector) -> GPIO20, with 470R..4.7k pull-up to 3.3 V
```

MIDI OUT (ESP32-C6 -> DIN), MIDI 1.0 3.3 V variant (MMA CA-033):

```
3.3 V --[33R]--> DIN pin 4
GPIO21 --[10R]--> DIN pin 5
GND ------------> DIN pin 2 (shield)
```

Notes
- UART1, 31250 baud, 8N1. UART0 (GPIO16/17) stays the console via the DevKit's USB-UART chip.
- Avoid strapping pins (GPIO4, 5, 8, 9, 15) for MIDI.
- Power: the DevKit's USB-C. Later pedals can be powered from the same 5 V rail; never connect anything to DIN pins 1 and 3.
