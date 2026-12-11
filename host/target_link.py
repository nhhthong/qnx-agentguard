# SPDX-License-Identifier: MIT
"""Line-protocol client for agentd (QNX) and agsim (docs/SPEC.md, "Giao thức TCP 7777").

One request is one ASCII line of at most 2048 bytes; one reply is one JSON line. After a lost link
the client reconnects on the next request. Only PING, TELEM and EVENTS are ever sent again: a
command with an effect (DRIVE, ESTOP, SCENARIO, RESET, ATTACK, CHAT) whose reply was lost raises
LinkError instead, because the target may already have acted on it. A link the target has already
closed is noticed before sending, so the first command after an agentd restart goes out on a
new connection.
"""
import json
import select
import socket
import time

MAX_LINE = 2048
RETRY_SAFE = frozenset({"PING", "TELEM", "EVENTS"})


class LinkError(Exception):
    """The target could not be reached, or a reply was lost."""


class TargetLink:
    def __init__(self, host="127.0.0.1", port=7777, timeout=5.0):
        self.host, self.port, self.timeout = host, port, timeout
        self._sock = None
        self._file = None

    def close(self):
        if self._file:
            self._file.close()
        if self._sock:
            self._sock.close()
        self._sock = self._file = None

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()

    def _connect(self):
        try:
            self._sock = socket.create_connection((self.host, self.port), timeout=self.timeout)
        except OSError as e:
            self._sock = None
            raise LinkError("connect %s:%d: %s" % (self.host, self.port, e)) from e
        self._file = self._sock.makefile("rb")

    def _exchange(self, data, timeout):
        """Sends one line and reads one reply line; returns None when the link dropped or timed out."""
        try:
            self._sock.settimeout(timeout)
            self._sock.sendall(data)
            raw = self._file.readline(MAX_LINE * 64)
        except OSError:
            raw = b""
        if not raw.endswith(b"\n"):
            self.close()
            return None
        return raw

    def request(self, line, timeout=None):
        """Sends one request line and returns the decoded reply (a dict with `ok`). `timeout`
        (seconds) overrides the link's for this reply, e.g. for a CHAT that waits on the LLM."""
        data = line.encode("ascii")   # UnicodeEncodeError (a ValueError) for non-ASCII text
        if any(c in data for c in (b"\n", b"\r", b"\0")):
            raise ValueError("request must be one line without CR, LF or NUL")
        if len(data) > MAX_LINE:
            raise ValueError("request longer than %d bytes" % MAX_LINE)
        verb = line.split(" ", 1)[0]
        if self._sock is not None and select.select([self._sock], [], [], 0)[0]:
            self.close()   # the target closed the link (e.g. agentd restarted) or sent unasked bytes
        for attempt in (1, 2):
            if self._sock is None:
                self._connect()
            raw = self._exchange(data + b"\n", self.timeout if timeout is None else timeout)
            if raw is not None:
                try:
                    reply = json.loads(raw)
                except (ValueError, RecursionError) as e:   # RecursionError: deeply nested reply
                    self.close()
                    raise LinkError("bad reply to %s: %s" % (verb, e)) from e
                if not isinstance(reply, dict):
                    self.close()
                    raise LinkError("bad reply to %s: not an object" % verb)
                return reply
            if verb not in RETRY_SAFE or attempt == 2:
                raise LinkError("link lost before the reply to %s; not sent again" % verb)
        raise AssertionError("unreachable")

    def ping(self):
        return self.request("PING")

    def telem(self):
        return self.request("TELEM")

    def events(self, n=20):
        return self.request("EVENTS %d" % n)

    def wait_online(self, timeout=10.0, since=None):
        """Reconnects until PING answers; returns the seconds since `since` (time.monotonic())
        or since the call. Used to measure how long agentd takes to come back. Gives up after
        `timeout` even when the target accepts the connection but never answers."""
        start = time.monotonic() if since is None else since
        end = time.monotonic() + timeout
        saved = self.timeout
        self.close()
        try:
            while True:
                left = end - time.monotonic()
                if left <= 0:
                    raise LinkError("target not back within %.1f s" % timeout)
                # A PING makes at most 2 attempts, each a connect and a read: 4 waits in all.
                self.timeout = max(0.01, min(saved, left / 4))
                try:
                    if self.ping().get("ok"):
                        return time.monotonic() - start
                except LinkError:
                    pass
                time.sleep(min(0.05, max(0.0, end - time.monotonic())))
        finally:
            self.timeout = saved
