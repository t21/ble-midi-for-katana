# Amp pedal hardware

Drawings and the same text: the "Amp pedal hardware" tab of the plan doc.

The amp pedal uses 8 push-button rotary encoders, one colour display that shows all 8 values (your Adafruit 2.0" ST7789 for the prototype), and a Bright footswitch, run by your ESP32-C6-Zero. Two MCP23017 chips read the encoders, because the Zero has too few pins for 24 encoder wires. The parts to buy cost about 580 SEK at Electrokit, before the box.

## Which board

Build the prototype on the C6-Zero you have, and move the finished pedal to a Waveshare ESP32-S3-Touch-LCD-2, which has the same 2.0" 320 x 240 ST7789 screen as your Adafruit display built in. The pedal firmware will be written for both; only the pin table and the chip target differ.

| Board | Display | Wiring this pedal needs | Price (SEK) | Use it for |
|---|---|---|---|---|
| ESP32-C6-Zero (yours) + your Adafruit 2.0" ST7789 | Separate, 7 wires | 12 of its 17 free pins, with the two MCP23017 | 0 | The prototype, now |
| [Waveshare ESP32-S3-Touch-LCD-2](https://www.electrokit.com/esp32-s3-utvecklingskort-med-2lcd-240x320px-touch-och-kamera), art. 41036405 | Built in: 2.0" 320 x 240 ST7789, touch | 5 wires: its own I2C bus (GPIO47/48, shared with the touch chip) to the MCP23017s, INT, MIDI RX and TX. The camera pins on its header are free when no camera is plugged in | 329 | The finished pedal: no display wiring, one board in the box |
| [Waveshare ESP32-S3-DEV-KIT-N16R8](https://www.electrokit.com/en/esp32-s3-dev-board-16mb-psram-8mb), art. 41036450 | Separate | 33 pins to wire everything straight to the board; it has about 24 that are safe to use | 179 | Not recommended: it still needs the MCP23017s unless the push buttons go |
| Electrokit's smaller display boards (C6 with 1.47" or 1.69", S3 with 1.28" round or 1.69") | Built in, 1.28" to 1.69" | | 189 to 329 | Not recommended: too small for 8 values on a floor pedal |

The [Waveshare ESP32-C6-Touch-AMOLED-1.64](https://www.electrokit.com/esp32-c6-utvecklingskort-usb-c-med-1.64amoled-280x456px-och-touch) (art. 41036475, 379 SEK) also works: its header has I2C and UART pins, so the MCP23017s and MIDI need the same 5 wires. Its AMOLED is very readable on a dark stage, but at 1.64" each of the 8 tiles is about a third smaller than on a 2.0" screen. It uses a CO5300 controller over QSPI, so it needs a different display driver from the ST7789 you prototype with.

More GPIOs don't remove the expander chips. 8 encoders with push buttons are 24 inputs, and with the display, MIDI, footswitch and LED the pedal needs 33 pins. Even a full ESP32-S3 dev kit has only about 24 safe ones; the rest are flash, PSRAM, USB or boot pins. The two MCP23017s solve it on any board for 64 SEK, and the encoders need the same number of wires either way.

The S3 boards are fine for a pedal: pedals talk DIN, not Bluetooth, and ESP-IDF v6.1 and the Docker build support the S3. Sources: [Electrokit's display boards](https://www.electrokit.com/display-med-mikrokontroller/), the [ESP32-S3-Touch-LCD-2 schematic](https://files.waveshare.com/wiki/ESP32-S3-LCD-2/ESP32-S3-Touch-LCD-2-SchDoc.pdf) and the [S3-DEV-KIT pinout](https://www.circuitstate.com/pinouts/waveshare-esp32-s3-dev-kit-nxr8-wi-fi-development-board-pinout-diagram-arduino-reference/).

## Why encoders and a display

Encoders and a display make the pedal show what the amp really has, so there is nothing to "pick up".

- A pot has a fixed position. After a channel change it disagrees with the amp, so the plan needed pickup (the knob does nothing until it passes the amp's value).
- An encoder only says "one step up" or "one step down". The pedal keeps each value from the amp's reports (the bridge echoes them as CCs on DIN), adds the steps, and sends the new value as an ordinary CC. The CC map and the bridge stay as they are.
- The display shows the 8 values in the same 2 x 4 layout as the knobs, so you always see what you are about to change. It also shows the channel and the Bright state.
- Turning fast moves in bigger steps (acceleration), so a quick turn sweeps the whole range and a slow turn still moves one step at a time.
- The encoder push buttons are free extras. Proposal: push Type to switch between the 5 panel amps and all 26 amp types; push any other knob to show its value large.

If the encoders you have at home are 5-pin modules (marked CLK, DT, SW, +, GND), they work too: connect + to 3V3, never 5V. They have pull-up resistors on board, which does no harm.

## Parts from Electrokit

Prices include VAT and were read from electrokit.com in December 2026; some product pages were cached copies from October, so check stock in the cart.

| Part | Electrokit art. no. | Qty | Price (SEK) | Notes |
|---|---|---|---|---|
| [Rotary encoder 24 ppr with push button, Bourns PEC11R](https://electrokit.com/en/rotationsenkoder-24-p/v-med-tryckknapp-fasta-lagen) | 41017819 | 10 | 288 | 8 + 2 spare; 10+ gives 28.80 each. 6 mm D shaft, panel mount |
| [MCP23017-E/SP DIP-28 I2C I/O expander](https://www.electrokit.com/mcp23017-e/sp-dip-28n-i2c-i/o-expander) | 41011482 | 2 | 64 | Plugs into a breadboard. The Qwiic breakout version is out of stock |
| Display: your Adafruit 2.0" 320x240 ST7789 | | 1 | 0 | Already yours. Bigger option with the Zero: [2.4" Waveshare ILI9341](https://www.electrokit.com/lcd-2.4320x240-tft-spi), 41036074, 199 SEK |
| [Knob, rubber, black, 16 mm, D shaft](https://electrokit.com/en/ratt-gummi-svart-16x14.7mm-d-axel) | 41017919 | 8 | 128 | Fits the encoder shaft |
| [Footswitch 3PDT, momentary](https://www.electrokit.com/fotomkopplare-3-pol-on-onlodoron) | 41017751 | 1 | 39 | For Bright. The SPDT footswitch 41004260 is out of stock |
| [H11L1 optocoupler](https://www.electrokit.com/h11l1-dip-6-optokopplare-schmittrigger) | 41020568 | 1 | 6.50 | Only for the DIN stage (step 6) |
| [DIN socket 5-pin 180°, chassis](https://www.electrokit.com/din-hona-5-pol-chassi-180) | 41002835 | 2 | 30 | MIDI IN and OUT, DIN stage only. A PCB version is 41003352 |
| Resistors: 2 x 4.7 kΩ, 1 x 10 kΩ, 1 x 1 kΩ, 1 x 220 Ω (x2), 33 Ω, 10 Ω | search "Motstånd metallfilm" | 1 set | about 10 | 220 Ω: one for the LED, one for MIDI IN |
| 100 nF ceramic capacitors | search "Kondensator keramisk 100nF" | 3 | about 5 | One per MCP23017, one for the H11L1 |
| 1N4148 diode, one 3 mm or 5 mm LED | 40310010 (diode) | 1 each | about 5 | Diode for MIDI IN; LED shows Bright |
| Breadboard (830 points) and jumper wires | | as needed | | Skip if you already have them |

About 580 SEK in total with your own display, plus 329 SEK later if the finished pedal moves to the S3 display board. The box comes after the breadboard works: 8 knobs, the display and a footswitch need roughly 190 x 120 mm (a Hammond 1590DD size).

## How it connects

```
                 SPI (5 wires)                                I2C: SDA, SCL, INT
 2.0" display  <--------------->  ESP32-C6-Zero  <-------+-------------------------> MCP23017 A (0x20)
 (ST7789)                          USB-C power           |                           encoders 1-4
                                                         +-------------------------> MCP23017 B (0x21)
 Bridge (C6 N8) <-- MIDI ------>  GPIO20 RX / GPIO21 TX                              encoders 5-8,
                 3 wires now,                                                        Bright switch + LED
                 DIN later
```

Front panel: knobs 1-4 (Type, Gain, Volume, Bass) above the display, 5-8 (Middle, Treble, Presence, Chain) below it, each over or under its own tile; the Bright footswitch and its LED at the bottom. The display is landscape 320 x 240: a status line (channel, Bright, link) and 8 tiles of 80 x 107. A tile shows "--" until the amp has reported its value.

## Pin map

The 3.3 V rail and GND rail on the breadboard feed everything. The C6-Zero's 3.3 V regulator gives 800 mA; the whole pedal uses under 100 mA.

| C6-Zero pin | Connects to | Wire colour (suggestion) |
|---|---|---|
| 3V3 | Breadboard + rail | red |
| GND | Breadboard − rail | black |
| GPIO0 | I2C SDA: pin 13 of both MCP23017, plus 4.7 kΩ to 3V3 | blue |
| GPIO1 | I2C SCL: pin 12 of both MCP23017, plus 4.7 kΩ to 3V3 | yellow |
| GPIO2 | INT: pin 20 (INTA) of both MCP23017, plus 10 kΩ to 3V3 | white |
| GPIO18 | Display MOSI | green |
| GPIO19 | Display SCK | orange |
| GPIO14 | Display TCS (TFT chip select) | purple |
| GPIO22 | Display D/C | grey |
| GPIO3 | Display RST | brown |
| GPIO20 | MIDI RX (from the bridge) | |
| GPIO21 | MIDI TX (to the bridge) | |
| Free | GPIO4 and GPIO5 (keep for an expression pedal, they are analog inputs), GPIO15, 16, 17 | |

Display Vin goes to 3V3 and GND to GND. Leave MISO, the SD-card chip select and Lite unconnected; the backlight is on by default. GPIO8 (LED) and GPIO9 (BOOT) stay unused as on the test peer.

| MCP23017 pin | Chip A (address 0x20): encoders 1-4 | Chip B (address 0x21): encoders 5-8 |
|---|---|---|
| 9 VDD | 3V3, and 100 nF to pin 10 | same |
| 10 VSS | GND | same |
| 12 SCL / 13 SDA | GPIO1 / GPIO0 | same |
| 15 A0 | GND | **3V3** (this is the only difference) |
| 16 A1, 17 A2 | GND | GND |
| 18 RESET | 3V3 (the chip does nothing if this floats) | same |
| 20 INTA | GPIO2 | GPIO2 |
| 21, 22, 23 (GPA0-2) | Encoder 1 Type: A, B, push | Encoder 5 Middle: A, B, push |
| 24, 25, 26 (GPA3-5) | Encoder 2 Gain: A, B, push | Encoder 6 Treble: A, B, push |
| 27 (GPA6) | free | Bright footswitch |
| 1, 2, 3 (GPB0-2) | Encoder 3 Volume: A, B, push | Encoder 7 Presence: A, B, push |
| 4, 5, 6 (GPB3-5) | Encoder 4 Bass: A, B, push | Encoder 8 Chain: A, B, push |
| 7 (GPB6) | free | free |
| 8 (GPB7) and 28 (GPA7) | leave unconnected | pin 8 drives the Bright LED; pin 28 unconnected |

GPA7 and GPB7 are output-only on MCP23017 chips made since 2022, which is why each chip takes only 4 encoders ([Hackaday on the change](https://hackaday.com/2023/02/03/mcp23017-went-through-shortage-hell-lost-two-inputs)).

## Wiring one encoder

Every encoder is wired the same way, only the MCP23017 pins change.

- Look at the encoder from the shaft side with the 3 pins towards you: left is A, middle is C (common), right is B. The 2 pins on the other side are the push switch.
- C goes to GND. One push-switch pin goes to GND, the other to the push input.
- A and B go to their MCP23017 pins. No resistors: the chip's internal pull-ups are switched on in firmware.
- If a direction comes out backwards, swap A and B (or flip it in the firmware table).
- The Bourns encoders have panel tabs and do not sit in a breadboard. Solder about 10 cm of wire to each of the 5 pins and plug the wire ends into the breadboard.

## Bright footswitch and LED

- Footswitch: a 3PDT has 3 rows of 3 lugs; use one row. Find the outer lug that connects to the middle lug only while the switch is pressed (multimeter, beep mode). Middle lug to MCP23017 B pin 27, that outer lug to GND.
- LED: MCP23017 B pin 8 → 220 Ω → LED anode (long leg); LED cathode (short leg) → GND.
- Each press toggles Bright. The LED shows what the amp reports, so it is also right when Bright changes from BOSS TONE STUDIO.

## Step by step

Each step can be tested before the next one. Firmware for each step comes in the pedal firmware, which will replace the test peer on the Zero.

1. **Power rails.** Put the Zero at one end of the breadboard. Zero 3V3 to the + rail, Zero GND to the − rail. Plug in USB and measure 3.3 V between the rails.
2. **Display.** Connect the 7 display wires as in the pin map (Vin, GND, MOSI, SCK, TCS, D/C, RST). Test: the display shows the 8 tiles with dummy values.
3. **First MCP23017 and two encoders.** Place chip A across the breadboard's middle gap, notch towards the Zero. Wire pins 9, 10, 15-18 and the 100 nF. Run SDA and SCL with their 4.7 kΩ pull-ups, and INTA to GPIO2 with the 10 kΩ pull-up. Wire encoders 1 and 2. Test: the console logs `i2c: found 0x20`, and turning each knob changes its tile.
4. **All encoders.** Wire encoders 3 and 4 to chip A. Place chip B, wire it like chip A except pin 15 to 3V3, and wire encoders 5-8. Test: `found 0x20 0x21`, all 8 tiles move, every push button logs a press.
5. **Footswitch, LED and the bridge.** Wire the footswitch and LED. Connect to the bridge with 3 wires, as for the test peer: Zero GPIO21 → N8 GPIO20, N8 GPIO21 → Zero GPIO20, GND to GND. Test: knobs change the amp, the amp's own knobs change the display, Bright toggles and its LED follows.
6. **DIN (later).** Add MIDI IN and MIDI OUT on the pedal with the circuit in [hardware.md](hardware.md) (H11L1 output to GPIO20, GPIO21 to the OUT socket), and the same on the bridge. Then the 3-wire link becomes a 5-pin MIDI cable in each direction.

## Firmware notes

- MCP23017 setup: IOCON = 0x44 (INT pins mirrored and open-drain, so both chips share GPIO2), all encoder pins inputs with pull-ups and interrupt-on-change. On each INT, read both ports of the chip that fired.
- Encoder decoding: a quadrature state table, which ignores contact bounce. One detent = one step, with acceleration on fast turns.
- Display: ESP-IDF's esp_lcd with its built-in ST7789 driver on SPI2 at 40 MHz, the same driver as the S3 board's screen; only the tile that changed is redrawn.
- Values: each knob keeps the amp's last reported value, adds the steps, and sends an absolute CC on the existing map (CC 14-20, 62, 63). Until the amp has reported a value, the tile shows "--" and the knob sends nothing.
