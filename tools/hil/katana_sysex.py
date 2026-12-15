"""Roland / KATANA-AIR SysEx helpers (mirror of components/midi_core/roland_sysex.c).

Messages are lists of ints without the F0/F7 framing, as mido expects for SysEx.
"""

ROLAND = 0x41
DT1 = 0x12
RQ1 = 0x11
KATANA_AIR_MODEL = (0x00, 0x00, 0x00, 0x50)  # original KATANA-AIR; AIR EX: check identity reply

ADDR_EDITOR_MODE = (0x7F, 0x00, 0x00, 0x01)
ADDR_CHANNEL = (0x00, 0x01, 0x00, 0x00)
ADDR_ACTIVE_PATCH = (0x60, 0x00, 0x00, 0x00)
ADDR_AMP_TYPE = (0x60, 0x00, 0x00, 0x51)


def checksum(data):
    return (128 - (sum(data) & 0x7F)) & 0x7F


def dt1(addr, data, model=KATANA_AIR_MODEL, device_id=0x00):
    body = list(addr) + list(data)
    return [ROLAND, device_id, *model, DT1, *body, checksum(body)]


def rq1(addr, size, model=KATANA_AIR_MODEL, device_id=0x00):
    sz = [(size >> 21) & 0x7F, (size >> 14) & 0x7F, (size >> 7) & 0x7F, size & 0x7F]
    body = list(addr) + sz
    return [ROLAND, device_id, *model, RQ1, *body, checksum(body)]


def identity_request(device_id=0x7F):
    return [0x7E, device_id, 0x06, 0x01]


def editor_mode(on=True, model=KATANA_AIR_MODEL):
    return dt1(ADDR_EDITOR_MODE, [1 if on else 0], model)


def select_channel(channel, model=KATANA_AIR_MODEL):
    """0 = Panel, 1..3 = A1..A3, 4..6 = B1..B3"""
    if not 0 <= channel <= 6:
        raise ValueError("channel must be 0..6")
    return dt1(ADDR_CHANNEL, [0x00, channel], model)


def parse(data):
    """Parse a Roland exclusive body (no F0/F7). Returns dict or None."""
    d = list(data)
    if len(d) < 12 or d[0] != ROLAND:
        return None
    body = d[7:-1]
    if checksum(body) != d[-1]:
        return None
    return {"device_id": d[1], "model": tuple(d[2:6]), "command": d[6],
            "addr": tuple(d[7:11]), "data": d[11:-1]}


def hexs(data):
    return " ".join(f"{b:02X}" for b in data)


if __name__ == "__main__":
    # Same frame the C unit test checks (MkII model 0x33 -> checksum 0x7F)
    assert hexs(dt1(ADDR_EDITOR_MODE, [1], (0, 0, 0, 0x33))) == "41 00 00 00 00 33 12 7F 00 00 01 01 7F"
    print("editor mode on:", "F0", hexs(editor_mode()), "F7")
