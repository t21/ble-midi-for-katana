"""Talk to the bridge's serial console (the N8's CH343 port) while keeping its whole log.

A background thread reads every line with the time it arrived, so a test can send a command
and then wait for log lines that come later, such as a reconnect after `link drop`.
"""
import re
import threading
import time

import serial

import link_log


class BridgeConsole:
    def __init__(self, port, baud=115200, logfile=None):
        self._s = serial.Serial()
        self._s.port, self._s.baudrate, self._s.timeout = port, baud, 0.1
        self._s.dtr = self._s.rts = False  # opening the port may still restart the N8
        self._s.open()
        self._lines = []  # (time, line)
        self._lock = threading.Lock()
        self._stop = False
        self._log = open(logfile, "a", encoding="utf-8") if logfile else None
        self._t = threading.Thread(target=self._reader, daemon=True)
        self._t.start()

    def _reader(self):
        buf = b""
        while not self._stop:
            try:
                buf += self._s.read(4096)
            except serial.SerialException:
                time.sleep(0.2)
                continue
            *done, buf = buf.split(b"\n")
            for raw in done:
                line = raw.decode(errors="replace").rstrip("\r")
                now = time.monotonic()
                with self._lock:
                    self._lines.append((now, line))
                if self._log:
                    self._log.write(f"{time.strftime('%H:%M:%S')} {line}\n")
                    self._log.flush()

    def close(self):
        self._stop = True
        self._t.join(1)
        self._s.close()
        if self._log:
            self._log.close()

    # ---- reading ----

    def mark(self):
        """A position in the log; pass it as `since` to look only at what came after."""
        with self._lock:
            return len(self._lines)

    def lines(self, since=0):
        with self._lock:
            return [l for _, l in self._lines[since:]]

    def events(self, since=0):
        return link_log.parse(self.lines(since))

    def wait_event(self, kind, since=0, timeout=30, detail=None):
        """Wait for an event of this kind after `since`; return (event, mark after it) or (None, mark)."""
        end = time.monotonic() + timeout
        while True:
            lines = self.lines(since)
            for i, line in enumerate(lines):
                ev = link_log.parse_line(line)
                if ev and ev[0] == kind and (detail is None or ev[1] == detail):
                    return ev + (line,), since + i + 1
            if time.monotonic() >= end:
                return None, since + len(lines)
            time.sleep(0.1)

    def wait_ready(self, since=0, timeout=90):
        """Wait until the link is ready and the patch has been read; return the mark after it."""
        ev, m = self.wait_event("ready", since, timeout)
        if not ev:
            return None
        ev, m2 = self.wait_event("patch", m, 15)
        return m2 if ev else m

    # ---- commands ----

    def cmd(self, text, settle=1.0, expect=None):
        """Send one console command and return the lines that came back within `settle` seconds
        (or as soon as a line matches the regex `expect`)."""
        m = self.mark()
        self._s.write(f"\r\n{text}\r\n".encode())
        end = time.monotonic() + settle
        rx = re.compile(expect) if expect else None
        while time.monotonic() < end:
            if rx and any(rx.search(l) for l in self.lines(m)):
                break
            time.sleep(0.05)
        return [l for l in self.lines(m) if l.strip() and l.strip() != text and not l.startswith("katana>")]

    def link(self):
        """Run `link` and return its fields as a dict of strings."""
        for line in self.cmd("link", settle=2, expect=r"LINK connected="):
            i = line.find("LINK connected=")
            if i >= 0:
                return dict(kv.split("=", 1) for kv in line[i:].split()[1:] if "=" in kv)
        return {}
