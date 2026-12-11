# SPDX-License-Identifier: MIT
"""Starts build/host/agsim on a free loopback port for each test module."""
import json
import os
import socket
import subprocess
import time

import pytest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
AGSIM = os.path.join(ROOT, "build", "host", "agsim")


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


@pytest.fixture(scope="module")
def agsim():
    port = free_port()
    proc = subprocess.Popen([AGSIM, "-p", str(port), "-m"],
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    deadline = time.monotonic() + 3.0
    while True:
        try:
            socket.create_connection(("127.0.0.1", port), timeout=0.2).close()
            break
        except OSError:
            if proc.poll() is not None or time.monotonic() > deadline:
                proc.kill()
                raise RuntimeError("agsim did not start")
            time.sleep(0.05)
    yield port
    proc.terminate()
    proc.wait(timeout=3)


@pytest.fixture
def agsim_own():
    """A private agsim for one test (crash_self restarts the server; others must not see it)."""
    port = free_port()
    proc = subprocess.Popen([AGSIM, "-p", str(port), "-m"],
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    deadline = time.monotonic() + 3.0
    while True:
        try:
            socket.create_connection(("127.0.0.1", port), timeout=0.2).close()
            break
        except OSError:
            if proc.poll() is not None or time.monotonic() > deadline:
                proc.kill()
                raise RuntimeError("agsim did not start")
            time.sleep(0.05)
    yield port
    proc.terminate()
    proc.wait(timeout=3)


def make_cert(d, name):
    """Self-signed certificate for DNS:localhost in d; returns (crt, key) paths."""
    key, crt = os.path.join(d, name + ".key"), os.path.join(d, name + ".crt")
    subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "1",
                    "-subj", "/CN=localhost", "-addext", "subjectAltName=DNS:localhost",
                    "-keyout", key, "-out", crt],
                   check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return crt, key


def start_agsim(conf, stderr_path):
    """Starts agsim with -c conf (no mock) on a free port, stderr to stderr_path; returns (proc, port)
    like run_agsim in test_sim.py."""
    port = free_port()
    err = open(stderr_path, "wb")
    proc = subprocess.Popen([AGSIM, "-p", str(port), "-c", conf], cwd=ROOT,
                            stdout=subprocess.DEVNULL, stderr=err)
    err.close()
    deadline = time.monotonic() + 3.0
    while True:
        try:
            socket.create_connection(("127.0.0.1", port), timeout=0.2).close()
            return proc, port
        except OSError:
            if proc.poll() is not None or time.monotonic() > deadline:
                proc.kill()
                raise RuntimeError("agsim did not start")
            time.sleep(0.05)


def _strings(o):
    """Every string in a decoded JSON value, object member names included."""
    if isinstance(o, str):
        yield o
    elif isinstance(o, dict):
        for k, v in o.items():
            yield k
            yield from _strings(v)
    elif isinstance(o, list):
        for v in o:
            yield from _strings(v)


def assert_no_secret(secret, *blobs, piece=8):
    """Shared canary (CLAUDE.md rule table): no piece of `piece` characters of secret appears in any blob,
    raw or after JSON decoding of each line (an escaped quote must not hide the key)."""
    assert len(secret) >= piece
    pieces = {secret[i:i + piece] for i in range(len(secret) - piece + 1)}
    for blob in blobs:
        texts = [blob.decode("utf-8", "replace") if isinstance(blob, bytes) else blob]
        for line in texts[0].splitlines():
            try:
                texts.extend(_strings(json.loads(line)))
            except ValueError:
                pass
        for t in texts:
            hit = next((p for p in pieces if p in t), None)
            assert hit is None, "secret piece %r leaked" % hit
