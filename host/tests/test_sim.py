# SPDX-License-Identifier: MIT
"""End-to-end tests of the line protocol against the Linux simulator (no isolation is proven here)."""
import json
import socket
import time

TELEM_FIELDS = {"v", "steer", "target_v", "obstacle_m", "state", "p50_us", "p99_us", "max_us",
                "misses", "ticks", "clamp_count", "last_cmd_age_ms", "served_prio",
                "control_prio", "keepalive"}


class Conn:
    def __init__(self, port):
        self.s = socket.create_connection(("127.0.0.1", port), timeout=3)
        self.f = self.s.makefile("rb")

    def ask(self, line):
        self.s.sendall(line.encode() + b"\n")
        return json.loads(self.f.readline())

    def close(self):
        self.f.close()
        self.s.close()


def test_ping(agsim):
    c = Conn(agsim)
    r = c.ask("PING")
    c.close()
    assert r["ok"] is True
    assert r["platform"] == "sim"
    assert r["agent_ready"] is False
    assert "model" in r


def test_telem_fields(agsim):
    c = Conn(agsim)
    r = c.ask("TELEM")
    c.close()
    assert r["ok"] is True
    assert TELEM_FIELDS <= set(r)
    assert r["obstacle_m"] is None
    assert r["state"] == "WATCHDOG_STOP"
    assert r["served_prio"] == 0 and r["v"] == 0


def test_unknown(agsim):
    c = Conn(agsim)
    r = c.ask("FLY 3")
    c.close()
    assert r["ok"] is False and r["error"]


def test_nul_byte(agsim):
    c = Conn(agsim)
    c.s.sendall(b"PING\x00garbage\n")
    r = json.loads(c.f.readline())
    assert r["ok"] is False and "NUL" in r["error"]
    assert c.ask("PING")["ok"] is True   # connection stays usable
    c.close()


def test_long_line(agsim):
    c = Conn(agsim)
    c.s.sendall(b"A" * 3000 + b"\n")
    r = json.loads(c.f.readline())
    assert r["ok"] is False and "long" in r["error"]
    assert c.f.readline() == b""     # server closed the connection
    c.close()


def test_connection_limit(agsim):
    conns = [Conn(agsim) for _ in range(16)]
    for c in conns:
        assert c.ask("PING")["ok"] is True
    extra = Conn(agsim)
    line = extra.f.readline()
    assert json.loads(line)["ok"] is False
    assert extra.f.readline() == b""
    extra.close()
    for c in conns:
        c.close()
    time.sleep(0.2)
    c = Conn(agsim)                   # slots are freed again
    assert c.ask("PING")["ok"] is True
    c.close()


def test_ticks_advance(agsim):
    c = Conn(agsim)
    t0 = c.ask("TELEM")["ticks"]
    time.sleep(0.5)
    t1 = c.ask("TELEM")["ticks"]
    c.close()
    assert 30 <= t1 - t0 <= 70        # 10 ms period, generous for a shared runner
