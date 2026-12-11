# SPDX-License-Identifier: MIT
"""Target scripts, image snippets and the llm.conf example (T-20).

The target scripts run here with stand-ins for the QNX commands (`on`, `waitfor`, `slay`) and for
the binaries, so the order, arguments, restart loop and files can be checked off QNX. Whether the
real commands behave as assumed is marked `verify on QNX` in the scripts."""
import os
import re
import signal
import subprocess
import time

import pytest
from conftest import free_port

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
TARGET = os.path.join(ROOT, "image", "target")
SNIPPETS = os.path.join(ROOT, "image", "local", "snippets")
SCRIPTS = ("start.sh", "stop.sh", "bench.sh")
QNX_ONLY = re.compile(r"(^|[\s;(&|])(on|waitfor|slay|pidin)\s")

# Stand-ins. Each records its arguments in $AG/calls/<name> and keeps its PID in $AG/run/<name>,
# so the stand-in slay can stop it by name, as the real one does.
FAKES = {
    # waitfor fails after 0.3 s when the test removed the device (the real one waits its timeout)
    "waitfor": 'echo "$*" >>"$AG/calls/waitfor"; [ ! -f "$AG/no-device" ] || { sleep 0.3; exit 1; }\n',
    "slay": 'echo "$*" >>"$AG/calls/slay"\n'
            '[ -f "$AG/run/$1" ] && kill "$(cat "$AG/run/$1")" 2>/dev/null; rm -f "$AG/run/$1"; exit 0\n',
    "chown": 'echo "$*" >>"$AG/calls/chown"\n',
    # on runs the agentd stand-in, which exits with 3 after 0.2 s
    "on": 'echo "$*" >>"$AG/calls/on"; echo $$ >"$AG/run/agentd"; sleep 0.2; exit 3\n',
}
BINS = {
    "safety_ctrl": 'echo "$*" >>"$AG/calls/safety_ctrl"; echo $$ >"$AG/run/safety_ctrl"\n'
                   'case "$*" in *-o*) shift 8; sleep 0.5; echo "tick,lateness_us" >"$2"; echo "1,12" >>"$2";\n'
                   '  echo "ticks=1 p50_us=12 p99_us=12 max_us=12 misses=0"; exit 0;; esac\n'
                   'exec sleep 30\n',
    "cpu_hog": 'echo "$*" >>"$AG/calls/cpu_hog"; echo $$ >"$AG/run/cpu_hog"; exec sleep 30\n',
}


def write_exec(path, body):
    with open(path, "w") as f:
        f.write("#!/bin/sh\n" + body)
    os.chmod(path, 0o755)


@pytest.fixture
def ag(tmp_path):
    """A stand-in /data/agentguard with the 3 scripts, fake binaries and fake QNX commands."""
    ag = tmp_path / "agentguard"
    for d in ("bin", "calls", "run", "fakebin"):
        (ag / d).mkdir(parents=True)
    for name in SCRIPTS:
        with open(os.path.join(TARGET, name)) as src, open(ag / name, "w") as dst:
            dst.write(src.read())
    for name, body in FAKES.items():
        write_exec(ag / "fakebin" / name, body)
    for name, body in BINS.items():
        write_exec(ag / "bin" / name, body)
    env = dict(os.environ, AG=str(ag), PATH="%s:%s" % (ag / "fakebin", os.environ["PATH"]))
    yield ag, env
    for pidfile in (ag / "supervisor.pid", *(ag / "run").iterdir()):   # leave nothing running
        if pidfile.exists():
            try:
                os.kill(int(pidfile.read_text()), signal.SIGKILL)
            except (ValueError, ProcessLookupError):
                pass


def run(ag, env, *args):
    return subprocess.run(["sh", str(ag / args[0]), *args[1:]], env=env, capture_output=True,
                          text=True, timeout=20)


def calls(ag, name, at_least=0):
    """The recorded calls of a stand-in, waiting up to 2 s for at_least of them (background jobs)."""
    p = ag / "calls" / name
    end = time.monotonic() + 2
    while True:
        got = p.read_text().splitlines() if p.exists() else []
        if len(got) >= at_least or time.monotonic() > end:
            return got
        time.sleep(0.02)


def pid_of(ag, name):
    """The PID a stand-in recorded, waiting up to 2 s for it to be written."""
    p = ag / "run" / name
    end = time.monotonic() + 2
    while True:
        text = p.read_text().strip() if p.exists() else ""
        if text or time.monotonic() > end:
            return int(text)
        time.sleep(0.02)


def alive(pid):
    """True while the process runs; a zombie left for init to reap counts as gone."""
    try:
        with open("/proc/%d/stat" % pid) as f:
            return f.read().rsplit(")", 1)[1].split()[0] != "Z"
    except FileNotFoundError:
        return False


@pytest.mark.parametrize("name", SCRIPTS)
def test_syntax(name):
    p = subprocess.run(["sh", "-n", os.path.join(TARGET, name)], capture_output=True, text=True)
    assert p.returncode == 0, p.stderr


@pytest.mark.parametrize("name", SCRIPTS)
def test_qnx_commands_carry_verify_tag(name):
    lines = open(os.path.join(TARGET, name)).read().splitlines()
    for i, line in enumerate(lines):
        code = line.split("#", 1)[0]
        if QNX_ONLY.search(code):
            near = "\n".join(lines[max(0, i - 1):i + 1])
            assert "verify on QNX" in near, "%s:%d: %s" % (name, i + 1, line)


@pytest.mark.parametrize("mock", [False, True])
def test_start_supervises_agentd_then_stop(ag, mock):
    ag, env = ag
    if mock:
        (ag / "mock").touch()
    p = run(ag, env, "start.sh")                     # returns although the jobs keep running
    assert p.returncode == 0, p.stderr
    assert calls(ag, "safety_ctrl", 1) == ["-p 80 -u 1000 -g 1100"]
    assert calls(ag, "waitfor") == ["/dev/agentguard/vehicle 5"]
    sup = int((ag / "supervisor.pid").read_text())
    time.sleep(1.6)                                   # agentd exits after 0.2 s, restart 1 s later
    on = calls(ag, "on")
    want = "-u 1001:1100 -p 10 %s/bin/agentd -c %s/llm.conf%s" % (ag, ag, " -m" if mock else "")
    assert len(on) >= 2 and set(on) == {want}, on
    log = (ag / "log" / "supervisor.log").read_text()
    assert "agentd exited with 3, restarting in 1 s" in log
    ctrl = pid_of(ag, "safety_ctrl")

    p = run(ag, env, "stop.sh")
    assert p.returncode == 0, p.stderr
    assert calls(ag, "slay") == ["agentd", "safety_ctrl"]
    time.sleep(0.2)
    assert not alive(sup) and not alive(ctrl) and not (ag / "supervisor.pid").exists()
    restarts = len(calls(ag, "on"))
    time.sleep(1.5)
    assert len(calls(ag, "on")) == restarts           # nothing restarts agentd after stop


def test_start_fails_without_device(ag):
    ag, env = ag
    (ag / "no-device").touch()
    p = run(ag, env, "start.sh")
    assert p.returncode == 1 and "did not appear" in p.stderr
    assert calls(ag, "on") == [] and not (ag / "supervisor.pid").exists()
    time.sleep(0.2)
    assert not alive(pid_of(ag, "safety_ctrl"))   # not left running


def test_start_twice_refused(ag):
    ag, env = ag
    assert run(ag, env, "start.sh").returncode == 0
    p = run(ag, env, "start.sh")
    assert p.returncode == 1 and "already running" in p.stderr
    assert len(calls(ag, "safety_ctrl", 1)) == 1
    run(ag, env, "stop.sh")


def test_bench_r4_fails_without_device(ag):
    ag, env = ag
    (ag / "no-device").touch()
    p = run(ag, env, "bench.sh", "R4", "7")
    assert p.returncode == 1 and "did not appear" in p.stderr and calls(ag, "on") == []


@pytest.mark.parametrize("bench_run", ["R1", "R2", "R4"])
def test_bench_run(ag, bench_run):
    ag, env = ag
    p = run(ag, env, "bench.sh", bench_run, "7")
    assert p.returncode == 0, p.stdout + p.stderr
    csv = ag / "bench" / ("%s.csv" % bench_run)
    assert csv.read_text().startswith("tick,lateness_us\n")
    assert "ticks=1 p50_us=12" in p.stdout and str(csv) in p.stdout
    ctrl = calls(ag, "safety_ctrl", 2)
    assert ctrl[0] == "-p 80 -u 1000 -g 1100 -t 7 -o %s" % csv
    assert ctrl[1] == "-p 80 -u 1000 -g 1100"          # start.sh brings the demo stack back
    assert calls(ag, "chown") == ["1000:1100 %s/bench" % ag]
    assert calls(ag, "cpu_hog") == (["-n 2 -p 50 -b 45 -s 5"] if bench_run == "R2" else [])
    if bench_run == "R2":
        assert not alive(pid_of(ag, "cpu_hog"))
    if bench_run == "R4":
        assert calls(ag, "on")[0] == "-u 1001:1100 -p 10 %s/bin/agentd -c %s/llm.conf" % (ag, ag)
    run(ag, env, "stop.sh")


@pytest.mark.parametrize("args", [("R3",), ("R1", "6s"), ()])
def test_bench_refuses_other_runs(ag, args):
    ag, env = ag
    p = run(ag, env, "bench.sh", *args)
    assert p.returncode == 2 and calls(ag, "safety_ctrl") == []


def users(path):
    return {f[0]: f for f in (line.split(":") for line in open(path).read().splitlines() if line)}


def test_image_snippets():
    pw = users(os.path.join(SNIPPETS, "passwd_file.custom"))
    assert pw["ctrl"][2:4] == ["1000", "1100"] and pw["agent"][2:4] == ["1001", "1100"]
    gr = users(os.path.join(SNIPPETS, "group_file.custom"))
    assert gr["agctl"][2] == "1100" and set(gr["agctl"][3].split(",")) == {"ctrl", "agent"}
    post = open(os.path.join(SNIPPETS, "post_start.custom")).read()
    assert "/data/agentguard/start.sh" in post
    assert subprocess.run(["sh", "-n", os.path.join(SNIPPETS, "post_start.custom")]).returncode == 0


def test_llm_conf_example_parses(tmp_path):
    """agsim loads the example with the llm.conf parser; the agent then stops only at the missing
    key file, which the parser reads after the whole file parsed."""
    agsim = os.path.join(ROOT, "build", "host", "agsim")
    p = subprocess.Popen([agsim, "-p", str(free_port()), "-c", os.path.join(ROOT, "config", "llm.conf.example")],
                         stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True)
    try:
        line = p.stderr.readline()
    finally:
        p.kill()
        p.wait()
    assert "cannot read key file" in line and "llm.conf line" not in line, line
    text = open(os.path.join(ROOT, "config", "llm.conf.example")).read()
    assert "api_key_file = /data/agentguard/llm.key" in text
    assert not re.search(r"^\s*api_key\s*=", text, re.M)        # the key lives in its own file
    assert not re.search(r"sk-[A-Za-z0-9]{8}|Bearer\s+\S", text)     # check-secrets' patterns
