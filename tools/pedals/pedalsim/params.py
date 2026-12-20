"""KATANA patch parameters by name, from docs/data/katana-tsl-map-1.0.0.csv (same table the bridge uses)."""
import csv
from dataclasses import dataclass
from pathlib import Path

CSV = Path(__file__).resolve().parents[3] / "docs" / "data" / "katana-tsl-map-1.0.0.csv"


@dataclass(frozen=True)
class Param:
    name: str
    block: int
    offset: int
    size: int  # 1, or 2 for 14-bit values sent as two 7-bit bytes, high first

    @property
    def addr(self):
        return (0x60, 0x00, self.block, self.offset)

    def encode(self, value):
        if self.size == 2:
            return [(value >> 7) & 0x7F, value & 0x7F]
        return [value & 0x7F]


def load(path=CSV):
    params = {}
    with open(path, newline="") as f:
        for row in csv.DictReader(f):
            block, offset = (int(x, 16) for x in row["Address"].split())
            params[row["TslName"]] = Param(row["TslName"], block, offset, int(row["Size"]))
    return params


PARAMS = load()
BY_ADDR = {(p.block, p.offset): p for p in PARAMS.values()}


def get(name):
    try:
        return PARAMS[name]
    except KeyError:
        raise KeyError(f"unknown KATANA parameter {name!r}") from None


def decode_dt1(addr, data):
    """Split a DT1 at a patch address (60 00 xx xx) into [(name, value)], one per parameter it covers."""
    if addr[0] != 0x60 or addr[1] != 0x00:
        return []
    out = []
    pos = (addr[2] << 7) | addr[3]
    i = 0
    while i < len(data):
        p = BY_ADDR.get(((pos + i) >> 7, (pos + i) & 0x7F))
        if p is None:
            i += 1
            continue
        if i + p.size > len(data):
            break
        v = 0
        for b in data[i:i + p.size]:
            v = (v << 7) | b
        out.append((p.name, v))
        i += p.size
    return out
