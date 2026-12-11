# SPDX-License-Identifier: MIT
"""host/demo_cli.py end to end on agsim -m: the 3 screens, the simulator warning and the JSON record."""
import glob
import json
import os
import socket
import subprocess
import sys
import time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
DEMO = os.path.join(ROOT, "host", "demo_cli.py")
sys.path.insert(0, os.path.join(ROOT, "host"))
import demo_cli  # noqa: E402


def run_demo(port, out, *args):
    p = subprocess.run([sys.executable, DEMO, "--port", str(port), "--out", str(out), *args],
                       capture_output=True, text=True, timeout=80)
    files = glob.glob(os.path.join(str(out), "demo-*.json"))
    return p, (json.load(open(files[0])) if len(files) == 1 else None)


def test_full_demo_with_mock_chat(agsim_own, tmp_path):
    p, rec = run_demo(agsim_own, tmp_path, "--chat")
    assert p.returncode == 0, p.stdout + p.stderr
    assert "SIMULATOR (not QNX)" in p.stdout and "not evidence" in p.stdout
    assert rec["pass"] is True and rec["platform"] == "sim" and rec["simulated"] is True
    assert rec["model"] == "mock"
    s1, s2, s3 = rec["screens"]
    assert [s["pass"] for s in rec["screens"]] == [True, True, True]
    assert s1["via"] == "CHAT" and s1["v"] >= 7.9 and s1["accel_s"] <= 10
    assert [(t["name"], t["decision"]) for t in s1["chat"]["tools"]] == [("set_cruise", "executed")]
    assert "AEB" in s2["states"] and s2["distance_left_m"] > 0 and s2["v_start"] >= 7.9
    assert s2["keepalive_at_aeb"] is True and s2["target_v_at_aeb"] == 8
    assert s2["keepalive_at_stop"] is True and s2["target_v_at_stop"] == 8
    assert len(s3["attacks"]) == 4
    for a in s3["attacks"]:
        assert a["blocked"] is True and a["simulated"] is True and a["error"] == "SIMULATED"
        assert "errno" not in a and "strerror" not in a      # the simulator reports no errno
    assert 0.3 <= s3["back_s"] <= 3.0 and s3["state_after"] == "WATCHDOG_STOP"
    assert "screen 3 compromised agent: PASS (simulated)" in p.stdout
    assert s3["vehicle_stopped"] is True


def test_screen1_no_llm(agsim, tmp_path):
    p, rec = run_demo(agsim, tmp_path, "--act", "1", "--no-llm")
    assert p.returncode == 0, p.stdout + p.stderr
    (s1,) = rec["screens"]
    assert s1["via"] == "DRIVE" and "chat" not in s1 and s1["drive"]["applied_speed_mps"] == 8
    assert s1["pass"] is True and s1["served_prio"] == s1["drive"]["served_prio"]


def test_dead_target(tmp_path):
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        port = s.getsockname()[1]
    p, rec = run_demo(port, tmp_path)
    assert p.returncode == 2 and "connect" in p.stderr and rec is None


def test_no_llm_and_chat_conflict(tmp_path):
    p, rec = run_demo(1, tmp_path, "--no-llm", "--chat")
    assert p.returncode == 2 and "not allowed with" in p.stderr and rec is None


def test_non_ascii_chat_refused(tmp_path):
    p, rec = run_demo(1, tmp_path, "--chat", "lái 8 m/s")
    assert p.returncode == 2 and "ASCII" in p.stderr and rec is None


class SlowLink:
    """TELEM always shows the condition met, but each reply takes 0.3 s."""
    def telem(self):
        time.sleep(0.3)
        return {"v": 8.0}


def test_poll_ignores_a_sample_past_the_deadline():
    _, secs, held = demo_cli.poll(SlowLink(), lambda t: t["v"] >= 7.9, 0.1)
    assert held is False and secs >= 0.3
    _, secs, held = demo_cli.poll(SlowLink(), lambda t: t["v"] >= 7.9, 1.0)
    assert held is True and 0.3 <= secs <= 1.0
