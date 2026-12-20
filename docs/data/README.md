# Data

`katana-tsl-map-1.0.0.csv` is the Katana patch parameter map from
[katana-dev/docs](https://github.com/katana-dev/docs) (`data/tsl-map-1.0.0.csv`), licensed
[CC-BY-SA-4.0](https://creativecommons.org/licenses/by-sa/4.0/). Unofficial, community reverse engineered.

Columns: `TslName` (name used in BOSS TONE STUDIO liveset files), `Address` (last two bytes of the
active-patch address `60 00 xx xx`), `Offset`, `Size` (1, or 2 for 14-bit values), `Supported`
(1 = the original Katana MkI supports it).

`tools/gen_katana_params.py` turns it into `components/midi_core/src/katana_params.c`.
