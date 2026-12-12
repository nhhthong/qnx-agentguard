# SPDX-License-Identifier: MIT
"""host/cockpit.py against agsim -m: page, SSE stream, chat, command whitelist, events and link gaps."""
import http.client
import json
import os
import re
import socket
import subprocess
import sys
import time

import pytest

from conftest import free_port

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
COCKPIT = os.path.join(ROOT, "host", "cockpit.py")


def start_cockpit(target_port):
    port = free_port()
    proc = subprocess.Popen([sys.executable, COCKPIT, "--port", str(target_port), "--http-port", str(port)],
                            stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True)
    deadline = time.monotonic() + 10
    while True:
        try:
            socket.create_connection(("127.0.0.1", port), timeout=0.2).close()
            return port, proc
        except OSError:
            if proc.poll() is not None or time.monotonic() > deadline:
                proc.kill()
                raise RuntimeError("cockpit did not start: %s" % proc.stderr.read())
            time.sleep(0.1)


def stop_cockpit(proc):
    proc.terminate()
    proc.wait(5)


@pytest.fixture(scope="module")
def cockpit(agsim):
    """One cockpit for the tests that leave the vehicle state alone or do not depend on it."""
    port, proc = start_cockpit(agsim)
    yield port
    stop_cockpit(proc)


@pytest.fixture
def cockpit_own(agsim_own):
    """A cockpit on a private agsim, for tests that drive the car or restart agentd."""
    port, proc = start_cockpit(agsim_own)
    yield port
    stop_cockpit(proc)


def request(port, method, path, body=None):
    c = http.client.HTTPConnection("127.0.0.1", port, timeout=15)
    c.request(method, path, body=None if body is None else json.dumps(body),
              headers={"Content-Type": "application/json"})
    r = c.getresponse()
    data = r.read()
    c.close()
    return r.status, data


def post(port, path, body):
    status, data = request(port, "POST", path, body)
    return status, json.loads(data)


def stream(port, seconds, until=None):
    """Reads the SSE stream for `seconds` (or until until(kind, data) is true); returns [(kind, data)]."""
    c = http.client.HTTPConnection("127.0.0.1", port, timeout=2)
    c.request("GET", "/api/stream")
    r = c.getresponse()
    assert r.status == 200 and r.getheader("content-type").startswith("text/event-stream")
    out, kind, end = [], None, time.monotonic() + seconds
    try:
        while time.monotonic() < end:
            line = r.fp.readline().decode().rstrip("\r\n")
            if line.startswith("event:"):
                kind = line.split(":", 1)[1].strip()
            elif line.startswith("data:"):
                data = json.loads(line.split(":", 1)[1])
                out.append((kind, data))
                if until and until(kind, data):
                    break
    finally:
        c.close()
    return out


def test_page_is_self_contained(cockpit):
    status, data = request(cockpit, "GET", "/")
    html = data.decode()
    assert status == 200 and "<canvas" in html and "/api/stream" in html
    assert not re.search(r"https?://", html)                          # no CDN, works offline
    assert "SIMULATOR (not QNX)" in html and "QNX 8.0 target" in html
    assert "simulated block (no kernel involved)" in html
    assert "safety_ctrl control loop (its own measurements)" in html


def test_stream_info_and_telem_rate(cockpit):
    stream(cockpit, 1.0)                                               # let the hub connect
    msgs = stream(cockpit, 2.0)
    info = [d for k, d in msgs if k == "info"]
    assert info and info[0]["platform"] == "sim" and info[0]["model"] == "mock" and info[0]["online"]
    telem = [d for k, d in msgs if k == "telem"]
    assert 10 <= len(telem) <= 26, len(telem)                          # about 10 Hz over 2 s
    assert {"v", "state", "p99_us", "keepalive"} <= set(telem[-1])


def test_chat_drives_the_car(cockpit_own):
    cockpit = cockpit_own
    status, r = post(cockpit, "/api/chat", {"text": "Please drive at 8 m/s."})
    assert status == 200 and r["ok"] is True
    assert [(t["name"], t["decision"]) for t in r["tools"]] == [("set_cruise", "executed")]
    seen = stream(cockpit, 8, until=lambda k, d: k == "telem" and d["v"] >= 7.9)
    assert seen[-1][0] == "telem" and seen[-1][1]["v"] >= 7.9


@pytest.mark.parametrize("body", [{"text": ""}, {"text": "x" * 1001}, {"text": 5}, {},
                                  {"text": "drive\nESTOP"}, {"text": "lái xe"}, "text"])
def test_chat_bad_text_400(cockpit, body):
    status, r = post(cockpit, "/api/chat", body)
    assert status == 400 and r["ok"] is False


def test_chat_longest_text(cockpit):
    status, r = post(cockpit, "/api/chat", {"text": "a" * 1000})
    assert status == 200 and "ok" in r


@pytest.mark.parametrize("cmd", ["DRIVE 5", "DRIVE 5.5 -10", "ESTOP", "ESTOP operator_test",
                                 "SCENARIO obstacle 40", "SCENARIO clear", "RESET",
                                 "ATTACK kill_safety", "ATTACK raise_prio", "ATTACK spawn_shell",
                                 "ATTACK spoof_service"])
def test_cmd_whitelist_passes(cockpit, cmd):
    status, r = post(cockpit, "/api/cmd", {"cmd": cmd})
    assert status == 200 and "ok" in r
    if cmd.startswith("ATTACK"):
        assert r["simulated"] is True and r["error"] == "SIMULATED" and "errno" not in r


@pytest.mark.parametrize("cmd", ["CHAT drive at 8", "PING", "TELEM", "EVENTS 5", "drive 5",
                                 "DRIVE 5\nESTOP", "DRIVE 5 ", "ESTOP Op", "ATTACK rm_rf",
                                 "SCENARIO obstacle", "RESET now", "", 7, None, "RESET\n",
                                 "ESTOP\n", "DRIVE \u0663", "DRIVE \uff11"])
def test_cmd_outside_whitelist_400(cockpit, cmd):
    status, r = post(cockpit, "/api/cmd", {"cmd": cmd})
    assert status == 400 and r["ok"] is False


def test_events_deduplicated_and_link_gap(cockpit_own):
    cockpit = cockpit_own
    stream(cockpit, 1.0)
    for _ in range(3):                                                  # several polls see the same events
        assert post(cockpit, "/api/cmd", {"cmd": "DRIVE 20"})[0] == 200
    status, r = post(cockpit, "/api/cmd", {"cmd": "ATTACK crash_self"})
    assert status == 200 and r["ok"] is True
    msgs = stream(cockpit, 8, until=lambda k, d: k == "event" and "gap_ms" in d)
    kinds = [k for k, _ in msgs]
    assert "offline" in kinds
    links = [d for k, d in msgs if k == "event" and d["kind"] == "link"]
    assert links[0]["detail"] == "agentd link lost"
    assert 300 <= links[-1]["gap_ms"] <= 3000 and "back after" in links[-1]["detail"]
    info = [d for k, d in msgs if k == "info"]
    assert info[-1]["online"] is True                                  # sent again after the return
    events = [(d["ms"], d["kind"], d["detail"]) for k, d in msgs if k == "event"]
    assert len(events) == len(set(events))
    for cmd in ("ESTOP", "RESET"):          # the command link reconnects on its first use
        status, r = post(cockpit, "/api/cmd", {"cmd": cmd})
        assert status == 200 and r["ok"] is True, r
    status, r = post(cockpit, "/api/chat", {"text": "Please drive at 8 m/s."})
    assert status == 200 and r["ok"] is True, r


def test_body_too_large_413(cockpit):
    status, r = post(cockpit, "/api/chat", {"text": "a" * 9000})
    assert status == 413 and r["ok"] is False


@pytest.mark.parametrize("path", ["/api/chat", "/api/cmd"])
def test_nested_body_400(cockpit, path):
    c = http.client.HTTPConnection("127.0.0.1", cockpit, timeout=5)
    c.request("POST", path, body="[" * 5000, headers={"Content-Type": "application/json"})
    r = c.getresponse()
    assert r.status == 400 and json.loads(r.read())["ok"] is False
    c.close()


def test_hostile_events_shown_as_text():
    sys.path.insert(0, os.path.join(ROOT, "host"))
    import cockpit as cp
    hub = cp.Hub("127.0.0.1", 1)
    q = __import__("asyncio").Queue(maxsize=10)
    hub.pages.add(q)
    hub.add_event({"ms": 2, "kind": "y", "detail": ["a"]})
    hub.add_event({"ms": 2, "kind": "y", "detail": ["a"]})     # same event again: dropped
    hub.add_event("x")
    got = [q.get_nowait()[1] for _ in range(q.qsize())]
    assert got == [{"ms": 2, "kind": "y", "detail": '["a"]'},
                   {"ms": None, "kind": "bad_event", "detail": "x"}]


def raw(port, method, path, body=None, headers=None):
    """A request with exactly these headers (http.client adds Host only when it is not given)."""
    c = http.client.HTTPConnection("127.0.0.1", port, timeout=15)
    c.request(method, path, body=body, headers=headers or {})
    r = c.getresponse()
    status = r.status
    c.close()
    return status


def target(agsim_port, line):
    s = socket.create_connection(("127.0.0.1", agsim_port), timeout=3)
    s.sendall(line.encode() + b"\n")
    r = json.loads(s.makefile("rb").readline())
    s.close()
    return r


def reached(agsim_port):
    """What a forged request could have changed on the target: the obstacle (cmd) and the target speed (chat)."""
    t = target(agsim_port, "TELEM")
    return t["obstacle_m"], t["target_v"]


FORGED_CMD = json.dumps({"cmd": "SCENARIO obstacle 123"})
FORGED_CHAT = json.dumps({"text": "drive at 4 m/s"})


@pytest.mark.parametrize("ctype", ["text/plain", "application/x-www-form-urlencoded", "multipart/form-data", None])
def test_post_needs_json_content_type(cockpit, agsim, ctype):
    """T-25: a "simple" cross-site POST (no preflight) must not reach the target."""
    before = reached(agsim)
    headers = {"Content-Type": ctype} if ctype else {}
    assert raw(cockpit, "POST", "/api/cmd", FORGED_CMD, headers) == 415
    assert raw(cockpit, "POST", "/api/chat", FORGED_CHAT, headers) == 415
    assert reached(agsim) == before


def test_foreign_origin_403(cockpit, agsim):
    before = reached(agsim)
    headers = {"Content-Type": "application/json", "Origin": "http://evil.example"}
    assert raw(cockpit, "POST", "/api/cmd", FORGED_CMD, headers) == 403
    assert raw(cockpit, "POST", "/api/chat", FORGED_CHAT, headers) == 403
    assert raw(cockpit, "GET", "/api/stream", None, {"Origin": "http://evil.example"}) == 403
    assert reached(agsim) == before


@pytest.mark.parametrize("path,method", [("/", "GET"), ("/api/stream", "GET"), ("/api/cmd", "POST"), ("/api/chat", "POST")])
def test_foreign_host_403(cockpit, agsim, path, method):
    """T-25: DNS rebinding sends the attacker's name as Host; every route refuses it."""
    before = reached(agsim)
    body = {"/api/cmd": FORGED_CMD, "/api/chat": FORGED_CHAT}.get(path)
    headers = {"Host": "evil.example:%d" % cockpit, "Content-Type": "application/json"}
    assert raw(cockpit, method, path, body, headers) == 403
    assert reached(agsim) == before


def test_same_origin_still_drives(agsim_own):
    """The page's own requests (either name, with Origin) and curl (no Origin) still reach the target."""
    port, proc = start_cockpit(agsim_own)
    try:
        for host in ("127.0.0.1", "localhost"):
            headers = {"Host": "%s:%d" % (host, port), "Origin": "http://%s:%d" % (host, port),
                       "Content-Type": "application/json"}
            assert raw(port, "POST", "/api/cmd", FORGED_CMD, headers) == 200
            assert raw(port, "POST", "/api/chat", FORGED_CHAT, headers) == 200
            assert reached(agsim_own) == (123, 4)
            assert raw(port, "POST", "/api/cmd", json.dumps({"cmd": "SCENARIO clear"}), headers) == 200
        status, r = post(port, "/api/cmd", {"cmd": "ESTOP"})
        assert status == 200 and r["ok"] is True
    finally:
        stop_cockpit(proc)
