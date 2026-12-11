# SPDX-License-Identifier: MIT
"""Starts build/host/agsim on a free loopback port for each test module."""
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
