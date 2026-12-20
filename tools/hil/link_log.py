"""Read the bridge's log as a list of connection events.

The firmware logs lines like
    I (469) ble: scanning for "KATANA-AIR"...
    I (470) led: scanning
    W (52113) ble: disconnected (reason 0x213)
This module turns them into events (kind, detail, line) that the connection tests check,
and has no hardware dependency, so its own tests run in CI.
"""
import re

ANSI = re.compile(r"\x1b\[[0-9;]*m")
# The console prompt ("katana> ") can share a line with a log line, so search rather than anchor.
LOG = re.compile(r"(?:^|\s)([IWE]) \((\d+)\) ([\w-]+): (.*)$")

LED_STATES = ("off", "scanning", "connecting", "ready", "error")

# (kind, tag, regex on the message). The first match wins.
RULES = [
    ("boot", "app_init", re.compile(r"App version:\s*(\S+)")),
    ("led", "led", re.compile(r"^(off|scanning|connecting|ready|error)\b")),
    ("scanning", "ble", re.compile(r"^scanning for")),
    ("directed", "ble", re.compile(r"^paired amp (\S+) is advertising directly")),
    ("found", "ble", re.compile(r"^found amp (\S+)")),
    ("attempt_failed", "ble", re.compile(r"^connection attempt failed: (-?\d+)")),
    ("connected", "ble", re.compile(r"^connected \(.*\), (known amp|not paired yet)")),
    ("pairing", "ble", re.compile(r"pairing now")),
    ("encrypted", "ble", re.compile(r"^link encrypted")),
    ("ready", "ble", re.compile(r"^BLE-MIDI link ready")),
    ("disconnected", "ble", re.compile(r"^disconnected \(reason (0x[0-9a-fA-F]+)\)")),
    ("forgot", "ble", re.compile(r"deleting our stored pairing")),
    ("encryption_failed", "ble", re.compile(r"^encryption/pairing failed")),
    ("patch", "bridge", re.compile(r"(\d+) of (\d+) blocks received")),
    ("host_reset", "ble", re.compile(r"NimBLE host reset")),
]

# Disconnect reasons as NimBLE reports them (0x200 + HCI error code).
REASONS = {
    0x208: "supervision timeout (the amp went away)",
    0x213: "the amp closed the connection",
    0x216: "the bridge closed the connection",
    0x222: "link-layer response timeout",
    0x23D: "MIC failure (stored keys rejected)",
    0x23E: "connection failed to be established",
}


def parse_line(line):
    """Return (kind, detail) for a log line, or None if it is not a connection event."""
    m = LOG.search(ANSI.sub("", line).strip())
    if not m:
        if line.strip() == "RESTART":
            return ("restart", "")
        return None
    _, _, tag, msg = m.groups()
    for kind, rtag, rx in RULES:
        if tag == rtag:
            r = rx.search(msg)
            if r:
                return (kind, r.group(1) if r.groups() else "")
    return None


def log_ms(line):
    """The N8's uptime in ms printed in a log line, or None."""
    m = LOG.search(ANSI.sub("", line).strip())
    return int(m.group(2)) if m else None


def parse(lines):
    out = []
    for line in lines:
        ev = parse_line(line)
        if ev:
            out.append(ev + (line.strip(),))
    return out


def led_states(events):
    """The LED states in the order they were logged, with repeats collapsed."""
    seq = []
    for kind, detail, _ in events:
        if kind == "led" and (not seq or seq[-1] != detail):
            seq.append(detail)
    return seq


def in_order(seq, expected):
    """True if `expected` appears in `seq` in this order (other items may come between)."""
    it = iter(seq)
    return all(any(x == want for x in it) for want in expected)


def reason_text(code):
    return REASONS.get(code, "unknown reason")
