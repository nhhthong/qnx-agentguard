# SPDX-License-Identifier: MIT
"""LLM HTTP/TLS transport (target/core/llm_http.c) driven through build/host/llm_probe against local
HTTP and HTTPS servers. Certificates are generated per run in a temp dir; nothing is committed."""
import os
import socket
import ssl
import subprocess
import threading
import time

import pytest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
PROBE = os.path.join(ROOT, "build", "host", "llm_probe")
BIG = 1024 * 1024


def make_cert(d, name):
    key, crt = os.path.join(d, name + ".key"), os.path.join(d, name + ".crt")
    subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "1",
                    "-subj", "/CN=localhost", "-addext", "subjectAltName=DNS:localhost",
                    "-keyout", key, "-out", crt],
                   check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return crt, key


def reply_for(target):
    """Canned reply chosen by the last path segment of the request target."""
    mode = target.rsplit("/", 1)[-1]
    if mode == "chunked":
        return (b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n"
                b"7\r\n{\"a\":\"c\r\n6;x=y\r\nhunked\r\n2\r\n\"}\r\n0\r\n\r\n")
    if mode == "close":
        return b"HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n\r\n{\"a\":\"close\"}"
    if mode == "big_cl":
        return b"HTTP/1.1 200 OK\r\nContent-Length: %d\r\n\r\n" % (BIG + 1) + b"a" * (BIG + 1)
    if mode == "big_close":
        return b"HTTP/1.1 200 OK\r\n\r\n" + b"a" * (BIG + 1)
    if mode == "big_chunked":
        chunks = b"10000\r\n" + b"a" * 0x10000 + b"\r\n"
        return (b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n"
                + chunks * (BIG // 0x10000) + b"1\r\na\r\n0\r\n\r\n")
    if mode == "exact":
        return b"HTTP/1.1 200 OK\r\nContent-Length: %d\r\n\r\n" % BIG + b"b" * BIG
    if mode == "stall":
        return None
    body = b"{\"a\":\"cl\"}"
    return b"HTTP/1.1 200 OK\r\nContent-Length: %d\r\n\r\n" % len(body) + body


class Server:
    """Raw HTTP/1.1 server on 127.0.0.1, optionally TLS. Records application bytes it read."""

    def __init__(self, ctx=None, stall_handshake=False):
        self.ctx, self.stall_handshake = ctx, stall_handshake
        self.ls = socket.socket()
        self.ls.bind(("127.0.0.1", 0))
        self.ls.listen(8)
        self.port = self.ls.getsockname()[1]
        self.app_bytes = 0
        self.requests = []
        self.conns = 0
        self.stop = threading.Event()
        threading.Thread(target=self.loop, daemon=True).start()

    def loop(self):
        while not self.stop.is_set():
            try:
                c, _ = self.ls.accept()
            except OSError:
                return
            self.conns += 1
            threading.Thread(target=self.serve, args=(c,), daemon=True).start()

    def serve(self, c):
        c.settimeout(5)
        try:
            if self.stall_handshake:
                self.stop.wait(5)
                return
            if self.ctx:
                c = self.ctx.wrap_socket(c, server_side=True)
            data = b""
            while b"\r\n\r\n" not in data:
                chunk = c.recv(65536)
                if not chunk:
                    return
                data += chunk
                self.app_bytes += len(chunk)
            head, body = data.split(b"\r\n\r\n", 1)
            clen = 0
            for line in head.split(b"\r\n")[1:]:
                k, _, v = line.partition(b":")
                if k.strip().lower() == b"content-length":
                    clen = int(v)
            while len(body) < clen:
                chunk = c.recv(65536)
                if not chunk:
                    break
                body += chunk
                self.app_bytes += len(chunk)
            self.requests.append((head, body))
            target = head.split(b"\r\n")[0].split(b" ")[1].decode()
            rep = reply_for(target)
            if rep is None:
                self.stop.wait(5)
                return
            c.sendall(rep)
        except (OSError, ssl.SSLError):
            pass
        finally:
            c.close()

    def close(self):
        self.stop.set()
        self.ls.close()


@pytest.fixture(scope="module")
def certs(tmp_path_factory):
    d = str(tmp_path_factory.mktemp("certs"))
    good_crt, good_key = make_cert(d, "server")
    other_crt, _ = make_cert(d, "other")
    return good_crt, good_key, other_crt


@pytest.fixture
def https(certs):
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.load_cert_chain(certs[0], certs[1])
    s = Server(ctx)
    yield s
    s.close()


@pytest.fixture
def http():
    s = Server()
    yield s
    s.close()


def probe(base_url, path, tls="on", ca=None, timeout_s=5, body='{"q":1}', run_timeout=30):
    cmd = [PROBE, "-T", tls, "-t", str(timeout_s), "-d", body]
    if ca:
        cmd += ["-c", ca]
    cmd += [base_url, path]
    t0 = time.monotonic()
    p = subprocess.run(cmd, capture_output=True, timeout=run_timeout)
    return p.returncode, p.stdout, p.stderr.decode(), time.monotonic() - t0


@pytest.mark.parametrize("mode,want", [("cl", b'{"a":"cl"}'), ("chunked", b'{"a":"chunked"}'),
                                       ("close", b'{"a":"close"}')])
def test_https_framings(https, certs, mode, want):
    rc, out, err, _ = probe("https://localhost:%d" % https.port, "/" + mode, ca=certs[0])
    assert rc == 0, err
    assert err.strip() == "status 200"
    assert out == want
    head, body = https.requests[0]
    assert head.startswith(b"POST /" + mode.encode() + b" HTTP/1.1\r\n")
    assert b"\r\nConnection: close" in head
    assert b"\r\nHost: localhost:%d" % https.port in head
    assert body == b'{"q":1}'


def test_untrusted_ca_sends_nothing(https, certs):
    rc, out, err, _ = probe("https://localhost:%d" % https.port, "/cl", ca=certs[2])
    assert rc == 1 and out == b""
    assert err.startswith("error tls:"), err
    assert https.conns == 1 and https.app_bytes == 0 and https.requests == []


def test_wrong_host_sends_nothing(https, certs):
    # The cert names only DNS:localhost, so 127.0.0.1 must fail hostname verification.
    rc, out, err, _ = probe("https://127.0.0.1:%d" % https.port, "/cl", ca=certs[0])
    assert rc == 1 and out == b""
    assert err.startswith("error tls:"), err
    assert https.conns == 1 and https.app_bytes == 0 and https.requests == []


@pytest.mark.parametrize("mode,want", [("cl", b'{"a":"cl"}'), ("chunked", b'{"a":"chunked"}'),
                                       ("close", b'{"a":"close"}')])
def test_http_tls_off(http, mode, want):
    rc, out, err, _ = probe("http://127.0.0.1:%d" % http.port, "/" + mode, tls="off")
    assert rc == 0, err
    assert out == want


def test_prefix_added_once(http):
    for base in ("http://127.0.0.1:%d/v1", "http://127.0.0.1:%d/v1/"):
        rc, _, err, _ = probe(base % http.port, "/chat/completions", tls="off")
        assert rc == 0, err
    targets = [h.split(b"\r\n")[0] for h, _ in http.requests]
    assert targets == [b"POST /v1/chat/completions HTTP/1.1"] * 2


def test_scheme_must_match_tls(http):
    rc, _, err, _ = probe("http://127.0.0.1:%d" % http.port, "/cl", tls="on")
    assert rc == 1 and err.startswith("error url:"), err
    rc, _, err, _ = probe("https://127.0.0.1:%d" % http.port, "/cl", tls="off")
    assert rc == 1 and err.startswith("error url:"), err
    assert http.conns == 0


@pytest.mark.parametrize("mode", ["big_cl", "big_close", "big_chunked"])
def test_body_over_cap_refused(http, mode):
    rc, out, err, _ = probe("http://127.0.0.1:%d" % http.port, "/" + mode, tls="off")
    assert rc == 1 and out == b""
    assert err.startswith("error too_large:"), err


def test_body_at_cap_accepted(https, certs):
    rc, out, err, _ = probe("https://localhost:%d" % https.port, "/exact", ca=certs[0])
    assert rc == 0, err
    assert out == b"b" * BIG


def test_stall_hits_deadline(http):
    rc, out, err, dt = probe("http://127.0.0.1:%d" % http.port, "/stall", tls="off", timeout_s=1)
    assert rc == 1 and err.startswith("error timeout:"), err
    assert 0.9 <= dt < 3.0
    assert len(http.requests) == 1   # the request went out; the reply never came


def test_tls_handshake_stall_hits_deadline(certs):
    s = Server(stall_handshake=True)
    try:
        rc, _, err, dt = probe("https://localhost:%d" % s.port, "/cl", ca=certs[0], timeout_s=1)
    finally:
        s.close()
    assert rc == 1 and err.startswith("error timeout:"), err
    assert 0.9 <= dt < 3.0


def test_connect_refused():
    with socket.socket() as t:
        t.bind(("127.0.0.1", 0))
        port = t.getsockname()[1]
    rc, _, err, _ = probe("http://127.0.0.1:%d" % port, "/cl", tls="off")
    assert rc == 1 and err.startswith("error connect:"), err
