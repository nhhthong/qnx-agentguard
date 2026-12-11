# SPDX-License-Identifier: MIT
"""host/target_link.py: line checks, what is sent again after a lost link, wait_online on agsim."""
import os
import socket
import sys
import threading
import time

import pytest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))
from target_link import LinkError, TargetLink  # noqa: E402


class FlakyServer:
    """Answers {"ok":true} on every connection except the first, which it closes right after
    reading one request. Records every request line it read."""

    def __init__(self):
        self.lines = []
        self.conns = 0
        self.srv = socket.create_server(("127.0.0.1", 0))
        self.port = self.srv.getsockname()[1]
        threading.Thread(target=self._run, daemon=True).start()

    def _run(self):
        while True:
            try:
                c, _ = self.srv.accept()
            except OSError:
                return
            self.conns += 1
            threading.Thread(target=self._serve, args=(c, self.conns == 1), daemon=True).start()

    def _serve(self, c, drop_first):
        f = c.makefile("rb")
        for line in f:
            self.lines.append(line.rstrip(b"\n").decode())
            if drop_first:
                break
            c.sendall(b'{"ok":true}\n')
        f.close()
        c.close()

    def close(self):
        self.srv.close()


@pytest.fixture
def flaky():
    s = FlakyServer()
    yield s
    s.close()


@pytest.mark.parametrize("line", ["PING", "TELEM", "EVENTS 50"])
def test_safe_request_sent_again(flaky, line):
    with TargetLink(port=flaky.port, timeout=2) as link:
        assert link.request(line) == {"ok": True}
    assert flaky.lines == [line, line] and flaky.conns == 2


@pytest.mark.parametrize("line", ["DRIVE 5", "ESTOP", "SCENARIO obstacle 40", "RESET",
                                  "ATTACK kill_safety", "CHAT go"])
def test_effect_never_sent_again(flaky, line):
    with TargetLink(port=flaky.port, timeout=2) as link:
        with pytest.raises(LinkError, match="not sent again"):
            link.request(line)
        assert flaky.lines == [line]
        assert link.request("TELEM") == {"ok": True}   # the next request reconnects
    assert flaky.lines == [line, "TELEM"]


@pytest.mark.parametrize("line", ["TELEM\nDRIVE 9", "DRIVE 5\r", "CHAT a\0b", "CHAT " + "x" * 2044,
                                  "CHAT café"])
def test_bad_line_refused_before_sending(flaky, line):
    with TargetLink(port=flaky.port, timeout=2) as link:
        with pytest.raises(ValueError):
            link.request(line)
    time.sleep(0.1)
    assert flaky.lines == [] and flaky.conns == 0


def test_longest_line_accepted(flaky):
    line = "CHAT " + "x" * 2043                    # 2048 bytes
    with TargetLink(port=flaky.port, timeout=2) as link:
        with pytest.raises(LinkError):              # the first connection drops it
            link.request(line)
    assert flaky.lines == [line]


def test_connect_refused():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        port = s.getsockname()[1]
    with pytest.raises(LinkError, match="connect"):
        TargetLink(port=port, timeout=1).ping()


def test_wait_online_after_crash(agsim_own):
    with TargetLink(port=agsim_own) as link:
        assert link.ping()["platform"] == "sim"
        r = link.request("ATTACK crash_self")
        t0 = time.monotonic()
        assert r["ok"] is True and r["simulated"] is True
        back = link.wait_online(timeout=5, since=t0)
        assert 0.3 <= back <= 3.0, back
        assert link.telem()["keepalive"] is False


def one_shot_server(reply):
    """Accepts connections and, if reply is not None, answers every request line with it;
    with reply None it reads and never answers. Returns (port, stop)."""
    srv = socket.create_server(("127.0.0.1", 0))
    held = []

    def serve(c):
        f = c.makefile("rb")
        for _ in f:
            if reply is not None:
                c.sendall(reply)

    def run():
        while True:
            try:
                c, _ = srv.accept()
            except OSError:
                return
            held.append(c)
            threading.Thread(target=serve, args=(c,), daemon=True).start()
    threading.Thread(target=run, daemon=True).start()

    def stop():
        srv.close()
        for c in held:
            c.close()
    return srv.getsockname()[1], stop


def test_wait_online_gives_up_on_silent_target():
    port, stop = one_shot_server(None)          # a hung agentd: accepts, never answers
    try:
        link = TargetLink(port=port, timeout=5)
        t = time.monotonic()
        with pytest.raises(LinkError, match="not back within 1.0 s"):
            link.wait_online(timeout=1.0)
        assert time.monotonic() - t < 1.5
        assert link.timeout == 5                   # the link's own timeout is restored
    finally:
        stop()


def test_deeply_nested_reply_is_link_error():
    port, stop = one_shot_server(b"[" * 100000 + b"\n")
    try:
        with TargetLink(port=port, timeout=2) as link:
            with pytest.raises(LinkError, match="bad reply to TELEM"):
                link.telem()
    finally:
        stop()


def test_command_after_target_closed_link_goes_on_new_connection():
    """agentd restarted between two commands: the next DRIVE is sent once, on a new connection."""
    srv = socket.create_server(("127.0.0.1", 0))
    seen = []

    def run():
        for n in range(2):
            c, _ = srv.accept()
            f = c.makefile("rb")
            seen.append((n, f.readline().decode().strip()))
            c.sendall(b'{"ok":true}\n')
            f.close()
            c.close()            # the first connection closes right after its reply
    t = threading.Thread(target=run, daemon=True)
    t.start()
    try:
        with TargetLink(port=srv.getsockname()[1], timeout=2) as link:
            assert link.request("ESTOP") == {"ok": True}
            time.sleep(0.2)
            assert link.request("DRIVE 5") == {"ok": True}
        t.join(2)
        assert seen == [(0, "ESTOP"), (1, "DRIVE 5")]
    finally:
        srv.close()
