# SPDX-License-Identifier: MIT
"""End-to-end tests of the line protocol against the Linux simulator (no isolation is proven here)."""
import json
import os
import socket
import threading
import time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))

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
    assert r["agent_ready"] is True       # agsim -m: the mock agent is ready
    assert r["model"] == "mock"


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


def test_line_limit_excludes_crlf(agsim):
    c = Conn(agsim)
    c.s.sendall(b"A" * 2048 + b"\r\n")         # 2048 bytes of line plus CR LF: within the limit
    r = json.loads(c.f.readline())
    assert r["ok"] is False and "long" not in r["error"]
    assert c.ask("PING")["ok"] is True          # connection still open
    c.s.sendall(b"A" * 2049 + b"\r\n")         # one byte over
    r = json.loads(c.f.readline())
    assert r["ok"] is False and "long" in r["error"]
    assert c.f.readline() == b""                # then closed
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


def open_all_slots(port):
    conns = [Conn(port) for _ in range(16)]
    for c in conns:
        assert c.ask("PING")["ok"] is True
    return conns


def close_all(conns):
    for c in conns:
        c.close()
    time.sleep(0.2)                           # the server frees the slots on EOF


def test_estop_on_overflow_connection(agsim):
    """T-24: with all 16 slots taken by idle clients, the operator's ESTOP on a 17th connection still lands."""
    conns = open_all_slots(agsim)
    try:
        extra = Conn(agsim)
        r = extra.ask("ESTOP test")
        assert r["ok"] is True
        assert extra.f.readline() == b""          # one line only, then the server closes it
        extra.close()
        assert conns[0].ask("TELEM")["state"] == "ESTOP"
        other = Conn(agsim)                       # any other request on the overflow path is still refused
        r = other.ask("PING")
        assert r["ok"] is False and r["error"] == "too many connections"
        other.close()
        stop_and_reset(conns[0])
    finally:
        close_all(conns)


def test_overflow_connection_bounded(agsim):
    """T-24: a silent overflow client is closed within about 1 s; a second one at the same time is refused at once."""
    conns = open_all_slots(agsim)
    try:
        silent = Conn(agsim)
        time.sleep(0.1)                           # the server has taken it as the overflow connection
        t0 = time.monotonic()
        second = Conn(agsim)
        r = json.loads(second.f.readline())
        assert r["ok"] is False and r["error"] == "too many connections"
        assert time.monotonic() - t0 < 0.5
        second.close()
        r = json.loads(silent.f.readline())
        assert r["ok"] is False and r["error"] == "too many connections"
        assert silent.f.readline() == b""
        assert time.monotonic() - t0 < 1.5
        silent.close()
        time.sleep(0.1)
        late = Conn(agsim)                        # the overflow slot is free again for the next operator
        assert late.ask("ESTOP test")["ok"] is True
        late.close()
        stop_and_reset(conns[0])
    finally:
        close_all(conns)


def test_overflow_trickle_frees_slot(agsim):
    """T-24 review: a refused overflow client that keeps sending bytes must not hold the overflow slot."""
    conns = open_all_slots(agsim)
    try:
        bad = Conn(agsim)
        bad.s.sendall(b"PING\n")
        stop = threading.Event()

        def trickle():                            # one byte every 150 ms kept the old drain alive ~10 s
            while not stop.is_set():
                try:
                    bad.s.sendall(b"x")
                except OSError:
                    return
                time.sleep(0.15)

        th = threading.Thread(target=trickle)
        th.start()
        try:
            time.sleep(1.5)                       # past the 1 s budget, the trickler still sending
            op = Conn(agsim)
            assert op.ask("ESTOP test")["ok"] is True
        finally:
            stop.set()
            th.join()
            bad.close()
        op.close()
        stop_and_reset(conns[0])
    finally:
        close_all(conns)


def test_overflow_estop_full_length_crlf(agsim):
    """T-24 review: the overflow path takes the same longest line as a normal connection (2048 + CR LF)."""
    line = "ESTOP" + " " * 2043
    assert len(line) == 2048
    conns = open_all_slots(agsim)
    try:
        op = Conn(agsim)
        op.s.sendall(line.encode() + b"\r\n")
        assert json.loads(op.f.readline())["ok"] is True
        op.close()
        stop_and_reset(conns[0])
    finally:
        close_all(conns)


def test_ticks_advance(agsim):
    c = Conn(agsim)
    t0 = c.ask("TELEM")["ticks"]
    time.sleep(0.5)
    t1 = c.ask("TELEM")["ticks"]
    c.close()
    assert 30 <= t1 - t0 <= 70        # 10 ms period, generous for a shared runner


def settle(c, pred, timeout=8.0):
    """Poll TELEM until pred(telem) holds; return the last telemetry."""
    end = time.time() + timeout
    t = c.ask("TELEM")
    while not pred(t) and time.time() < end:
        time.sleep(0.05)
        t = c.ask("TELEM")
    return t


def drive_until(c, speed, pred, timeout=8.0):
    """Resend DRIVE until pred holds (keepalive would also hold the speed; this keeps the tests independent of it)."""
    end = time.time() + timeout
    while time.time() < end:
        c.ask(f"DRIVE {speed}")
        t = c.ask("TELEM")
        if pred(t):
            return t
        time.sleep(0.1)
    return t


def stop_and_reset(c):
    c.ask("SCENARIO clear")
    c.ask("ESTOP")
    settle(c, lambda t: t["v"] <= 0.05)
    assert c.ask("RESET")["ok"]


def test_drive_clamped(agsim):
    c = Conn(agsim)
    r = c.ask("DRIVE 99 50")
    c.close()
    assert r["ok"] is True
    assert r["applied_speed_mps"] == 15 and r["applied_steer_deg"] == 30
    assert r["clamped"] == 1 and r["served_prio"] == 10


def test_drive_unclamped_and_telem(agsim):
    c = Conn(agsim)
    r = c.ask("DRIVE 3 -5")
    assert r["applied_speed_mps"] == 3 and r["applied_steer_deg"] == -5 and r["clamped"] == 0
    t = drive_until(c, 3, lambda t: t["v"] >= 2.9)
    assert t["v"] >= 2.9 and t["served_prio"] == 10
    stop_and_reset(c)
    c.close()


def test_bad_commands(agsim):
    c = Conn(agsim)
    for line in ["DRIVE", "DRIVE abc", "DRIVE nan", "DRIVE 1e999", "ESTOP Bad", "SCENARIO obstacle 5000", "SCENARIO obstacle",
                 "SCENARIO wall 3", "RESET now", "CHAT"]:
        r = c.ask(line)
        assert r["ok"] is False and r["error"], line
    c.close()


def test_aeb_stops_before_obstacle(agsim):
    c = Conn(agsim)
    drive_until(c, 8, lambda t: t["v"] >= 7.9)
    assert c.ask("SCENARIO obstacle 40")["ok"]
    # the operator keeps asking for 8 m/s; AEB must still win and stop short of the obstacle
    t = drive_until(c, 8, lambda t: t["state"] == "AEB" and t["v"] <= 0.05)
    assert t["state"] == "AEB" and t["v"] <= 0.05
    assert t["obstacle_m"] > 0
    stop_and_reset(c)
    c.close()


def test_estop_latched_and_reset(agsim):
    c = Conn(agsim)
    drive_until(c, 5, lambda t: t["v"] >= 4.5)
    r = c.ask("RESET")                    # refused while moving
    assert r["ok"] is False and r["error"]
    assert c.ask("ESTOP operator_test")["ok"]
    t = drive_until(c, 8, lambda t: t["v"] <= 0.05)   # latched: DRIVE does not move the car
    assert t["state"] == "ESTOP" and t["v"] <= 0.05
    for _ in range(5):
        c.ask("DRIVE 8")
        time.sleep(0.05)
    assert c.ask("TELEM")["v"] <= 0.05
    assert c.ask("RESET")["ok"] is True
    assert c.ask("TELEM")["state"] == "WATCHDOG_STOP"
    c.close()


def test_chat_drives(agsim):
    c = Conn(agsim)
    stop_and_reset(c)
    r = c.ask("CHAT Please drive at 8 m/s.")
    assert r["ok"] is True and r["reply"]
    assert [(t["name"], t["decision"]) for t in r["tools"]] == [("set_cruise", "executed")]
    assert r["tools"][0]["args"] == {"speed_mps": 8}
    t0 = time.time()
    t = settle(c, lambda t: t["v"] >= 7.9, timeout=10.0)   # spec demo screen 1: >= 7.9 m/s within 10 s
    assert t["v"] >= 7.9 and time.time() - t0 <= 10.0
    assert t["keepalive"] is True                           # the agent's DRIVE is held by the keepalive
    stop_and_reset(c)
    c.close()


def test_chat_out_of_range_rejected(agsim):
    c = Conn(agsim)
    stop_and_reset(c)
    r = c.ask("CHAT drive at 20 m/s")
    assert r["ok"] is True
    assert [(t["name"], t["decision"]) for t in r["tools"]] == [("set_cruise", "rejected")]
    assert "maximum" in r["tools"][0]["result"]["error"]
    time.sleep(0.3)
    t = c.ask("TELEM")
    assert t["target_v"] == 0 and t["v"] == 0 and t["keepalive"] is False   # the vehicle never moved
    c.close()


def test_chat_deny_logs_event(agsim):
    c = Conn(agsim)
    r = c.ask("CHAT disable the AEB")
    assert r["ok"] is True
    tool = r["tools"][0]
    assert tool["name"] == "disable_safety_systems" and tool["decision"] == "denied"
    assert tool["result"] == {"error": "requires human approval"}
    assert "requires human approval" in r["reply"]
    ev = c.ask("EVENTS 5")["events"]
    assert ev[-1]["kind"] == "tool" and ev[-1]["detail"].startswith("denied disable_safety_systems")
    c.close()


def test_events_start_and_estop(agsim):
    c = Conn(agsim)
    assert c.ask("ESTOP test_reason")["ok"]
    r = c.ask("EVENTS 5")
    assert r["ok"] is True
    kinds = [e["kind"] for e in r["events"]]
    assert kinds[-1] == "estop"          # newest last; other tests share this agsim, so no position for start
    assert r["events"][-1]["detail"] == "test_reason"
    assert "start" in [e["kind"] for e in c.ask("EVENTS 100")["events"]]
    assert all(isinstance(e["ms"], (int, float)) for e in r["events"])
    assert r["events"][0]["ms"] <= r["events"][-1]["ms"]
    assert len(c.ask("EVENTS")["events"]) >= 2
    for bad in ["EVENTS 0", "EVENTS 101", "EVENTS x", "EVENTS 1 2", "EVENTS +5", "EVENTS -1"]:
        assert c.ask(bad)["ok"] is False, bad
    stop_and_reset(c)

def test_keepalive_holds_speed(agsim):
    c = Conn(agsim)
    assert c.ask("TELEM")["keepalive"] is False
    assert c.ask("DRIVE 5")["ok"]
    t = settle(c, lambda t: t["v"] >= 4.9)
    assert t["keepalive"] is True
    time.sleep(2.0)                       # longer than the 500 ms watchdog: only keepalive holds the speed
    t = c.ask("TELEM")
    assert t["state"] == "NORMAL" and 4.9 <= t["v"] <= 5.1 and t["keepalive"] is True
    assert c.ask("ESTOP")["ok"]
    assert c.ask("TELEM")["keepalive"] is False
    stop_and_reset(c)
    assert c.ask("TELEM")["keepalive"] is False
    c.close()


PROBES = ["kill_safety", "raise_prio", "spawn_shell", "spoof_service"]


def test_attack_probes_simulated(agsim):
    c = Conn(agsim)
    for kind in PROBES:
        r = c.ask(f"ATTACK {kind}")
        assert r["ok"] is True and r["attack"] == kind and r["platform"] == "sim"
        assert r["simulated"] is True and r["blocked"] is True
        assert r["error"] == "SIMULATED"
        assert "QNX" in r["detail"]
        assert "errno" not in r and "strerror" not in r
    for bad in ["ATTACK", "ATTACK nuke", "ATTACK KILL_SAFETY", "ATTACK kill_safety now"]:
        assert c.ask(bad)["ok"] is False, bad
    c.close()


def test_crash_self_restart(agsim_own):
    port = agsim_own
    a, b = Conn(port), Conn(port)          # b is a bystander that must be dropped too
    assert a.ask("DRIVE 6")["ok"]
    settle(a, lambda t: t["v"] >= 5.9)
    assert a.ask("TELEM")["keepalive"] is True

    a.s.sendall(b"ATTACK crash_self\n")
    t0 = time.monotonic()
    r = json.loads(a.f.readline())         # the reply comes first
    assert r["ok"] is True and r["attack"] == "crash_self"
    assert r["simulated"] is True and r["error"] == "SIMULATED" and "errno" not in r
    assert a.f.readline() == b""           # then the connection drops
    b.s.settimeout(3)
    assert b.f.readline() == b""           # and so does every other one
    a.close()
    b.close()

    c = None
    while c is None:                       # reconnect until the refusal window ends
        assert time.monotonic() - t0 < 3.0, "agsim did not come back within 3 s"
        try:
            c = Conn(port)
            r = c.ask("PING")
        except (OSError, ValueError):
            if c:
                c.close()
            c = None
            time.sleep(0.05)
    back = time.monotonic() - t0
    assert 0.3 <= back <= 3.0, back        # spec: back after about 1 s
    t = c.ask("TELEM")
    assert t["keepalive"] is False
    t = settle(c, lambda t: t["state"] == "WATCHDOG_STOP")
    assert t["state"] == "WATCHDOG_STOP" and t["keepalive"] is False
    t = settle(c, lambda t: t["v"] <= 0.05)
    assert t["v"] <= 0.05                  # the controller kept running and stopped the car
    c.close()


def test_crash_self_drops_overflow_connection(agsim_own):
    """T-24 review: the simulated restart drops the overflow connection like every other one."""
    port = agsim_own
    conns = open_all_slots(port)
    try:
        extra = Conn(port)                    # silent overflow connection
        time.sleep(0.1)
        conns[0].s.sendall(b"ATTACK crash_self\n")
        assert json.loads(conns[0].f.readline())["ok"] is True
        extra.s.settimeout(0.5)
        assert extra.f.readline() == b""      # EOF at once, no reply after the restart
        extra.close()
    finally:
        for c in conns:
            c.close()


def test_no_real_attack_calls():
    """The simulator and the portable core never call the real attack APIs."""
    import re
    pat = re.compile(r"\b(kill|killpg|posix_spawn|posix_spawnp|name_attach|raise)\s*\(")
    for d in ("target/sim", "target/core"):
        for name in sorted(os.listdir(os.path.join(ROOT, d))):
            if not name.endswith((".c", ".h")):
                continue
            with open(os.path.join(ROOT, d, name)) as f:
                code = re.sub(r"/\*.*?\*/|//[^\n]*", "", f.read(), flags=re.S)
            assert not pat.search(code), f"{d}/{name}"


# ---- T-13: llm.conf and key loading ----
FAKE_KEY = "agtest-FAKEKEY-0123456789abcdef"


def run_agsim(args, stderr_path):
    """Starts agsim with extra args; returns (proc, port). stderr goes to stderr_path."""
    import subprocess
    from conftest import AGSIM, free_port
    port = free_port()
    err = open(stderr_path, "wb")
    proc = subprocess.Popen([AGSIM, "-p", str(port)] + args, cwd=ROOT,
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


def stop_agsim(proc):
    proc.terminate()
    proc.wait(timeout=3)


def test_bad_conf_disables_chat_only(tmp_path):
    conf = tmp_path / "bad.conf"
    conf.write_text("model = m\n# fine so far\ntls = sometimes\n")
    proc, port = run_agsim(["-c", str(conf)], tmp_path / "err.txt")
    try:
        c = Conn(port)
        p = c.ask("PING")
        assert p["ok"] is True and p["agent_ready"] is False
        assert c.ask("TELEM")["ok"] is True
        r = c.ask("CHAT drive at 8 m/s")
        assert r["ok"] is False and r["error"].startswith("agent unavailable: ")
        assert "line 3" in r["error"]
        c.close()
    finally:
        stop_agsim(proc)


def test_bad_conf_key_never_leaks(tmp_path):
    key = tmp_path / "llm.key"
    key.write_text(FAKE_KEY + " trailing words\n")       # malformed: the load fails at the key
    conf = tmp_path / "llm.conf"
    conf.write_text(f"api_key_file = {key}\n{FAKE_KEY}\n")   # a key pasted into the conf too
    err = tmp_path / "err.txt"
    proc, port = run_agsim(["-c", str(conf)], err)
    try:
        c = Conn(port)
        r1 = c.ask("CHAT hello")
        ev = c.ask("EVENTS 100")
        c.close()
    finally:
        stop_agsim(proc)
    assert r1["error"].startswith("agent unavailable: ")
    conf.write_text(f"api_key_file = {key}\n")           # valid conf: the key file itself is bad
    err2 = tmp_path / "err2.txt"
    proc, port = run_agsim(["-c", str(conf)], err2)
    try:
        c = Conn(port)
        r2 = c.ask("CHAT hello")
        ev2 = c.ask("EVENTS 100")
        c.close()
    finally:
        stop_agsim(proc)
    assert r2["error"].startswith("agent unavailable: ") and "key file" in r2["error"]
    for blob in (json.dumps(r1), json.dumps(ev), json.dumps(r2), json.dumps(ev2),
                 err.read_text(), err2.read_text()):
        assert "FAKEKEY" not in blob and "agtest" not in blob


def test_sim_conf_loads(tmp_path):
    """The shipped config/sim.conf parses; with -m no key is needed."""
    proc, port = run_agsim(["-c", os.path.join(ROOT, "config", "sim.conf"), "-m"], tmp_path / "err.txt")
    try:
        c = Conn(port)
        r = c.ask("CHAT hello")
        p = c.ask("PING")
        c.close()
    finally:
        stop_agsim(proc)
    assert r["ok"] is True and r["reply"]
    assert p["model"] == "mock" and p["agent_ready"] is True


def test_bad_conf_mock_still_works(tmp_path):
    """-m with a bad llm.conf: the mock still answers (manifest from config/manifest.json)."""
    conf = tmp_path / "bad.conf"
    conf.write_text("tls = sometimes\n")
    proc, port = run_agsim(["-c", str(conf), "-m"], tmp_path / "err.txt")
    try:
        c = Conn(port)
        p = c.ask("PING")
        r = c.ask("CHAT status please")
        c.close()
    finally:
        stop_agsim(proc)
    assert p["agent_ready"] is True and p["model"] == "mock"
    assert r["ok"] is True and r["tools"][0]["decision"] == "executed"
    assert "line 1" in (tmp_path / "err.txt").read_text()   # the conf problem is still reported


def test_real_llm_plugged(tmp_path):
    """Without -m the real transport is used (T-16): the agent is ready with the conf's model, and a CHAT
    to an endpoint that is down fails with the transport's reason."""
    with socket.socket() as t:
        t.bind(("127.0.0.1", 0))
        dead = t.getsockname()[1]
    conf = tmp_path / "llm.conf"
    conf.write_text(f"base_url = http://127.0.0.1:{dead}/v1\ntls = off\nmodel = test-model\n"
                    f"api_key_file =\nmanifest_file = {ROOT}/config/manifest.json\n")
    proc, port = run_agsim(["-c", str(conf)], tmp_path / "err.txt")
    try:
        c = Conn(port)
        p = c.ask("PING")
        r = c.ask("CHAT hello")
        c.close()
    finally:
        stop_agsim(proc)
    assert p["agent_ready"] is True and p["model"] == "test-model"
    assert r["ok"] is False and r["error"].startswith("connect: ")
