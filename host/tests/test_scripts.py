# SPDX-License-Identifier: MIT
"""Target scripts, image snippets and the llm.conf example (T-20).

The target scripts run here with stand-ins for the QNX commands (`on`, `waitfor`, `slay`) and for
the binaries, so the order, arguments, restart loop and files can be checked off QNX. Whether the
real commands behave as assumed is marked `verify on QNX` in the scripts."""
import os
import re
import signal
import subprocess
import sys
import threading
import time
from pathlib import Path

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
                   '  echo "ticks=1 p50_us=12 p99_us=12 max_us=12 misses=0 csv_dropped=0"; exit 0;; esac\n'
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


# --- Host scripts (T-21) -------------------------------------------------------------------------
# They run in a copy of the repository with stand-ins for the tools they call (ssh, scp, make,
# qemu, mkqnximage, qcc, sudo, pip ...). Each stand-in records its arguments in $CALLS/<name>, one
# call per line, and ssh also records its stdin, which is what the target would have received.
HOST_SCRIPTS = ("setup-host.sh", "setup-cloud.sh", "install-sdp.sh", "build-image.sh",
                "run-qemu-user.sh", "deploy.sh", "put-key.sh",
                "run-bench.sh", "test-target.sh", "test-attacks.sh")
HOST_QNX = re.compile(r"(^|[\s;(&|\"\'])(mkqnximage|qcc|slay|chown|source|pidin|slog2info|waitfor)\s")
RECORD = 'n=$(basename "$0"); echo "$*" >>"$CALLS/$n"; echo "$n $*" >>"$CALLS/all"\n'
HOST_FAKES = {
    # ssh: the target's answers. "test -f" says whether llm.conf exists there (FAKE_CONF=1).
    "ssh": RECORD + 'cat >>"$CALLS/ssh.stdin" 2>/dev/null </dev/stdin || true\n'
           '[ -n "$FAKE_SSH_FAIL" ] && exit 255\n'
           'case "$*" in *"$FAKE_SSH_FAIL_ON"*) [ -n "$FAKE_SSH_FAIL_ON" ] && exit "${FAKE_SSH_RC:-255}";; esac\n'
           'case "$*" in *"test -f"*) [ -n "$FAKE_CONF" ]; exit;; esac\n'
           # bench.sh R4 says when its agentd runs, after a moment, then records for a while
           'case "$*" in *"bench.sh R4"*) sleep 0.3; echo marker >>"$CALLS/all"\n'
           '  echo "bench.sh: R4: agentd started; send the load_gen.py traffic now"; sleep 0.3;; esac; exit 0\n',
    "scp": RECORD + '[ -z "$FAKE_SCP_FAIL" ] || exit 1\n',
    "make": RECORD,
    "qemu-system-x86_64": RECORD,
    "mkqnximage": RECORD + 'pwd >>"$CALLS/mkqnximage.cwd"\n',
    # qcc fails for the arch named in FAKE_QCC_BAD
    "qcc": RECORD + 'case "$*" in *"$FAKE_QCC_BAD"*) [ -n "$FAKE_QCC_BAD" ] && { echo "no such target" >&2; exit 1; };; esac\n'
           'for a; do case "$prev" in -o) : >"$a";; esac; prev=$a; done; exit 0\n',
    "sudo": RECORD,
    "pip": RECORD,
    "ssh-keygen": RECORD + 'for a; do case "$prev" in -f) : >"$a"; : >"$a.pub";; esac; prev=$a; done\n',
    # python3 -m venv .venv makes a venv whose pip is the pip stand-in
    "python3": RECORD + 'if [ "$1 $2" = "-m venv" ]; then mkdir -p "$3/bin"; ln -sf "$(command -v pip)" "$3/bin/pip"; fi\n',
    # PYTHON for the scripts: records host programs; with FAKE_PY_REAL a `-c` check really runs
    "demo-python": RECORD + '[ "$1" = -c ] && [ -n "$FAKE_PY_REAL" ] && exec "$REAL_PYTHON" "$@"\n'
                   'case "$1" in host/load_gen.py) [ -z "$FAKE_LG_FAIL" ] || exit 1;; esac; exit 0\n',
}


@pytest.fixture
def repo(tmp_path):
    """A copy of the files the host scripts use, a fake HOME and the stand-ins on PATH."""
    r = tmp_path / "repo"
    for d in ("scripts", "config", "image/target", "image/local/snippets", "host", "build/qnx-x86_64"):
        (r / d).mkdir(parents=True)
    for name in HOST_SCRIPTS:
        dst = r / "scripts" / name
        dst.write_text(open(os.path.join(ROOT, "scripts", name)).read())
        dst.chmod(0o755)
    for rel in ("host/target_link.py", "config/manifest.json", "config/llm.conf.example", "image/target/start.sh",
                "image/target/stop.sh", "image/target/bench.sh", "image/local/snippets/post_start.custom"):
        (r / rel).write_text(open(os.path.join(ROOT, rel)).read())
    for b in ("safety_ctrl", "agentd", "cpu_hog"):
        (r / "build/qnx-x86_64" / b).write_text("binary")
    home, fake, rec = tmp_path / "home", tmp_path / "fakebin", tmp_path / "calls"
    for d in (home / ".ssh", fake, rec):
        d.mkdir(parents=True)
    for name, body in HOST_FAKES.items():
        write_exec(fake / name, body)
    ca = tmp_path / "ca.crt"
    ca.write_text("CA")
    env = {"PATH": "%s:/usr/bin:/bin" % fake, "HOME": str(home), "CALLS": str(rec),
           "CA_BUNDLE": str(ca), "PYTHON": str(fake / "demo-python"), "REAL_PYTHON": sys.executable}
    return r, env, rec


def host_run(repo, name, *args, env=None, stdin=""):
    r, base, _ = repo
    return subprocess.run(["bash", str(r / "scripts" / name), *args], env=dict(base, **(env or {})),
                          input=stdin, capture_output=True, text=True, timeout=20, cwd="/")


def recorded(rec, name):
    p = rec / name
    return p.read_text().splitlines() if p.exists() else []


@pytest.mark.parametrize("name", HOST_SCRIPTS)
def test_host_script_syntax_and_usage(repo, name):
    path = os.path.join(ROOT, "scripts", name)
    assert subprocess.run(["bash", "-n", path], capture_output=True).returncode == 0
    assert open(path).readline().startswith("#!") and "SPDX-License-Identifier: MIT" in open(path).read()
    p = host_run(repo, name, "-h")
    assert p.returncode == 0 and "usage: scripts/%s" % name in p.stdout, p.stdout + p.stderr
    assert not os.listdir(repo[2])                    # -h runs nothing


@pytest.mark.parametrize("name", HOST_SCRIPTS)
def test_host_qnx_commands_carry_verify_tag(name):
    lines = open(os.path.join(ROOT, "scripts", name)).read().splitlines()
    for i, line in enumerate(lines):
        code = line.split("#", 1)[0]
        if HOST_QNX.search(code) and not re.search(r"\becho |command -v|^\s*printf", code):
            near = "\n".join(lines[max(0, i - 2):i + 1])
            assert "verify on QNX" in near, "%s:%d: %s" % (name, i + 1, line)


SECRET = "sk" + "-test0123456789abcdefSECRET"   # split: check-secrets scans this file


def test_put_key_sends_key_on_stdin_only(repo):
    r, _, rec = repo
    p = host_run(repo, "put-key.sh", stdin=SECRET + "\n")
    assert p.returncode == 0, p.stderr
    assert recorded(rec, "ssh.stdin") == [SECRET]                  # the target got it on stdin
    argv = (rec / "ssh").read_text()
    assert SECRET not in argv and SECRET not in p.stdout + p.stderr
    for part in ("-p 2222 root@127.0.0.1", "UserKnownHostsFile=output/known_hosts", "umask 077",
                 "chown 1001:1100 /data/agentguard/llm.key.tmp", "chmod 0400 /data/agentguard/llm.key.tmp",
                 "mv -f /data/agentguard/llm.key.tmp /data/agentguard/llm.key", "slay agentd"):
        assert part in argv, part
    assert argv.index("chmod 0400") < argv.index("mv -f")      # never readable under its final name
    for dirpath, _, files in os.walk(r):                       # no host file holds the key
        for f in files:
            assert SECRET not in open(os.path.join(dirpath, f), errors="replace").read(), f
    text = open(os.path.join(ROOT, "scripts", "put-key.sh")).read()
    assert "read -rs" in text and "set -x" not in text and "ssh -T -o BatchMode=yes" in text
    # a failed chown, chmod or mv on the target leaves no copy of the key behind
    assert "rm -f /data/agentguard/llm.key.tmp && umask 077" in argv
    assert "|| { rm -f /data/agentguard/llm.key.tmp; exit 1; }" in argv


def test_put_key_under_xtrace_hides_key(repo):
    r, base, rec = repo
    p = subprocess.run(["bash", "-x", str(r / "scripts/put-key.sh")], env=base, input=SECRET + "\n",
                       capture_output=True, text=True, timeout=20)
    assert p.returncode == 0 and SECRET not in p.stdout + p.stderr
    assert recorded(rec, "ssh.stdin") == [SECRET]


@pytest.mark.parametrize("key", ["", "two words", "sk-abc\r", "sk-\u00e9abc", "sk-\x01abc", "k" * 511])
def test_put_key_refuses_bad_key(repo, key):
    p = host_run(repo, "put-key.sh", stdin=key + "\n")
    assert p.returncode == 1 and "nothing sent" in p.stderr and recorded(repo[2], "ssh") == []
    assert not key.strip() or key not in p.stdout + p.stderr


def test_put_key_takes_longest_key(repo):
    p = host_run(repo, "put-key.sh", stdin="k" * 510 + "\n")
    assert p.returncode == 0 and recorded(repo[2], "ssh.stdin") == ["k" * 510]


def test_put_key_reports_ssh_failure(repo):
    p = host_run(repo, "put-key.sh", stdin=SECRET + "\n", env={"FAKE_SSH_FAIL": "1"})
    assert p.returncode == 1 and "not stored" in p.stderr and SECRET not in p.stdout + p.stderr


def qemu_image(repo):
    out = repo[0] / "output/image/output"
    out.mkdir(parents=True)
    (out / "ifs.bin").write_text("ifs")
    (out / "disk-qemu.vmdk").write_text("disk")


@pytest.mark.parametrize("nic", [None, "e1000"])
def test_run_qemu_forwards_localhost_only(repo, nic):
    qemu_image(repo)
    p = host_run(repo, "run-qemu-user.sh", env={"QEMU_NIC": nic} if nic else None)
    assert p.returncode == 0, p.stderr
    (argv,) = recorded(repo[2], "qemu-system-x86_64")
    assert "-smp 2 -m 1G" in argv
    fwd = re.findall(r"hostfwd=([^,\s]+)", argv)
    assert fwd == ["tcp:127.0.0.1:2222-:22", "tcp:127.0.0.1:7777-:7777"]
    assert "-netdev user," in argv and "-device %s,netdev=net0" % (nic or "virtio-net-pci") in argv


def test_run_qemu_needs_image(repo):
    p = host_run(repo, "run-qemu-user.sh")
    assert p.returncode == 1 and "build-image.sh" in p.stderr and recorded(repo[2], "qemu-system-x86_64") == []


@pytest.mark.parametrize("conf", ["host", "target", "none"])
def test_deploy(repo, conf):
    r, _, rec = repo
    if conf == "host":
        (r / "config/llm.conf").write_text("model = mock\n")
    p = host_run(repo, "deploy.sh", env={"FAKE_CONF": "1"} if conf == "target" else None)
    assert p.returncode == 0, p.stdout + p.stderr
    assert recorded(rec, "make") == ["qnx ARCH=x86_64"]
    ssh = recorded(rec, "ssh")
    assert all("-p 2222 root@127.0.0.1" in s and "UserKnownHostsFile=output/known_hosts" in s
               and "StrictHostKeyChecking=accept-new" in s for s in ssh)
    assert "/data/agentguard/stop.sh" in ssh[0] and ssh[-1].endswith("/data/agentguard/start.sh")
    scp = recorded(rec, "scp")
    dest = "root@127.0.0.1:/data/agentguard/"
    assert scp[0].endswith("build/qnx-x86_64/safety_ctrl build/qnx-x86_64/agentd build/qnx-x86_64/cpu_hog %sbin/" % dest)
    assert scp[1].endswith("config/manifest.json image/target/start.sh image/target/stop.sh "
                           "image/target/bench.sh %s" % dest)
    assert scp[2].endswith("ca.crt %sca-bundle.crt" % dest)
    conf_copy = [s for s in scp if s.endswith("llm.conf")]
    want = {"host": ["config/llm.conf"], "target": [], "none": ["config/llm.conf.example"]}[conf]
    assert [s.split()[-2] for s in conf_copy] == want
    assert recorded(rec, "demo-python")[-1] == "host/demo_cli.py --act 1 --no-llm"
    assert "wait_online(timeout=10)" in recorded(rec, "demo-python")[0]   # waits for agentd first
    order = [l.split()[0] + (" start" if l.endswith("start.sh") else "") for l in recorded(rec, "all")]
    assert order[0] == "make" and order[1] == "ssh" and order[2] == "scp"   # stop before any copy
    assert order[-3:] == ["ssh start", "demo-python", "demo-python"]       # start, wait, screen 1
    assert ("chmod 0755 /data/agentguard/bin/* /data/agentguard/start.sh /data/agentguard/stop.sh "
            "/data/agentguard/bench.sh && chmod 0644 /data/agentguard/manifest.json "
            "/data/agentguard/llm.conf /data/agentguard/ca-bundle.crt") in ssh[-1]
    assert "BatchMode=yes" in ssh[0]
    assert "/data/agentguard/stop.sh || exit 1" in ssh[0]


def test_deploy_stop_failure_copies_nothing(repo):
    p = host_run(repo, "deploy.sh", env={"FAKE_SSH_FAIL_ON": "stop.sh", "FAKE_SSH_RC": "1"})
    assert p.returncode == 1 and "could not stop the target" in p.stderr
    assert recorded(repo[2], "scp") == [] and recorded(repo[2], "demo-python") == []


@pytest.mark.parametrize("fail", ["scp", "conf-check"])
def test_deploy_failure_after_stop_says_target_stopped(repo, fail):
    env = {"FAKE_SCP_FAIL": "1"} if fail == "scp" else {"FAKE_SSH_FAIL_ON": "test -f"}
    p = host_run(repo, "deploy.sh", env=env)
    assert p.returncode != 0 and "the target is stopped" in p.stderr
    assert not any(l.endswith("start.sh") for l in recorded(repo[2], "ssh"))
    assert not any(l.endswith("llm.conf") for l in recorded(repo[2], "scp"))   # no example on ssh error


def test_deploy_stops_when_build_fails(repo):
    write_exec(Path(repo[1]["PATH"].split(":")[0]) / "make", RECORD + "exit 2\n")
    p = host_run(repo, "deploy.sh")
    assert p.returncode != 0 and recorded(repo[2], "ssh") == [] and recorded(repo[2], "demo-python") == []


def test_build_image(repo):
    r, env, rec = repo
    home = Path(env["HOME"])
    (home / ".ssh/id_ed25519.pub").write_text("ssh-ed25519 AAAA test")
    (r / "output").mkdir()
    (r / "output/known_hosts").write_text("old")
    p = host_run(repo, "build-image.sh")
    assert p.returncode == 0, p.stderr
    assert recorded(rec, "mkqnximage") == [
        "--type=qemu --arch=x86_64 --hostname=agentguard --ssh-ident=%s/.ssh/id_ed25519.pub --secpol=open --build" % home]
    assert recorded(rec, "mkqnximage.cwd") == [str(r / "output/image")]
    assert (r / "output/image/local/snippets/post_start.custom").exists()
    assert not (r / "output/known_hosts").exists()


def test_build_image_sources_sdp(repo, tmp_path):
    r, env, rec = repo
    (Path(env["HOME"]) / ".ssh/id_ed25519.pub").write_text("ssh-ed25519 AAAA test")
    sdp = tmp_path / "sdp"
    sdp.mkdir()
    (sdp / "qnxsdp-env.sh").write_text('QNX_HOST=%s; echo sourced >>"$CALLS/sdp"\n' % sdp)
    p = host_run(repo, "build-image.sh", env={"QNX_SDP": str(sdp)})
    assert p.returncode == 0 and recorded(rec, "sdp") == ["sourced"] and len(recorded(rec, "mkqnximage")) == 1


def test_build_image_needs_ssh_key(repo):
    p = host_run(repo, "build-image.sh")
    assert p.returncode == 1 and "setup-host.sh" in p.stderr and recorded(repo[2], "mkqnximage") == []


@pytest.mark.parametrize("bad", ["", "aarch64le"])
def test_install_sdp_checks_both_archs(repo, bad):
    p = host_run(repo, "install-sdp.sh", env={"QNX_HOST": "/opt/qnx", "FAKE_QCC_BAD": bad})
    qcc = recorded(repo[2], "qcc")
    assert [c.split()[0] for c in qcc] == ["-Vgcc_ntox86_64", "-Vgcc_ntoaarch64le"]
    assert recorded(repo[2], "mkqnximage") == ["--help"]
    if bad:
        assert p.returncode == 1 and "qcc aarch64le: FAILED" in p.stdout and "no such target" in p.stdout
    else:
        assert p.returncode == 0 and "SDP ready" in p.stdout, p.stdout + p.stderr


def test_install_sdp_without_sdp(repo):
    p = host_run(repo, "install-sdp.sh", env={"QNX_SDP": "/nonexistent"})
    assert p.returncode == 1 and "install the SDP first" in p.stderr and recorded(repo[2], "qcc") == []


def test_setup_cloud(repo):
    p = host_run(repo, "setup-cloud.sh")
    assert p.returncode == 0, p.stderr
    assert recorded(repo[2], "sudo") == ["apt-get update", "apt-get install -y build-essential libssl-dev openssl"]
    assert recorded(repo[2], "pip") == ["install -r host/requirements.txt"]


@pytest.mark.parametrize("has_key", [False, True])
def test_setup_host(repo, has_key):
    r, env, rec = repo
    if has_key:
        (Path(env["HOME"]) / ".ssh/id_ed25519").write_text("key")
    p = host_run(repo, "setup-host.sh")
    assert p.returncode == 0, p.stderr
    sudo = recorded(rec, "sudo")
    assert sudo[0] == "apt-get update" and "qemu-system-x86" in sudo[1] and "python3-venv" in sudo[1]
    assert recorded(rec, "python3") == ["-m venv .venv"] and recorded(rec, "pip") == ["install -r host/requirements.txt"]
    keygen = recorded(rec, "ssh-keygen")
    assert keygen == ([] if has_key else ['-t ed25519 -N  -C agentguard-qemu -f %s/.ssh/id_ed25519' % env["HOME"]])
    if not os.access("/dev/kvm", os.W_OK):
        assert "/dev/kvm is missing" in p.stdout



# --- Acceptance scripts (T-23) -------------------------------------------------------------------

@pytest.fixture
def fake_qnx():
    """A target that answers PING as QNX, so the platform check passes without one."""
    import socket
    srv = socket.socket()
    srv.bind(("127.0.0.1", 0))
    srv.listen()
    srv.settimeout(5)

    def serve():
        while True:
            try:
                c, _ = srv.accept()
            except OSError:
                return
            with c, c.makefile("rwb") as f:
                for line in f:
                    if line.strip() == b"PING":
                        f.write(b'{"ok":true,"platform":"qnx","agent_ready":true,"model":"mock"}\n')
                        f.flush()

    th = threading.Thread(target=serve, daemon=True)
    th.start()
    yield srv.getsockname()[1]
    srv.close()


def demo_calls(rec):
    return [c for c in recorded(rec, "demo-python") if not c.startswith("-c ")]


@pytest.mark.parametrize("name", ["test-attacks.sh", "test-target.sh"])
def test_acceptance_refuses_simulator(repo, agsim, name):
    p = host_run(repo, name, env={"FAKE_PY_REAL": "1", "TARGET_PORT": str(agsim)})
    assert p.returncode == 2 and "not 'qnx'" in p.stderr, p.stdout + p.stderr
    assert demo_calls(repo[2]) == [] and recorded(repo[2], "ssh") == []
    assert not (repo[0] / "output").exists() or not list((repo[0] / "output").glob("evidence-*"))


@pytest.mark.parametrize("name", ["test-attacks.sh", "test-target.sh"])
def test_acceptance_needs_target(repo, name):
    p = host_run(repo, name, env={"FAKE_PY_REAL": "1", "TARGET_PORT": str(free_port())})
    assert p.returncode == 2 and "no answer" in p.stderr and demo_calls(repo[2]) == []


def test_attacks_on_qnx_runs_screen_3(repo, fake_qnx):
    p = host_run(repo, "test-attacks.sh", env={"FAKE_PY_REAL": "1", "TARGET_PORT": str(fake_qnx)})
    assert p.returncode == 0, p.stderr
    assert demo_calls(repo[2]) == ["host/demo_cli.py --host 127.0.0.1 --port %d --act 3 --out output" % fake_qnx]


def test_target_evidence(repo, fake_qnx):
    r, _, rec = repo
    p = host_run(repo, "test-target.sh", env={"FAKE_PY_REAL": "1", "TARGET_PORT": str(fake_qnx)})
    assert p.returncode == 0, p.stderr
    (out,) = (r / "output").glob("evidence-*")
    (demo,) = demo_calls(rec)
    assert demo == "host/demo_cli.py --host 127.0.0.1 --port %d --act all --out output/%s" % (fake_qnx, out.name)
    assert (out / "target-facts.txt").exists() and (out / "slog2.txt").exists()
    ssh = (rec / "ssh").read_text()
    for part in ("pidin", "ls -l /dev/agentguard/vehicle", "cat /dev/agentguard/vehicle",
                 "ls -l /data/agentguard/llm.key", "supervisor.log", "slog2info -b safety_ctrl",
                 "slog2info -b agentd"):
        assert part in ssh, part
    # the key file is only listed: every mention of it is an `ls -l`
    at = [m.start() for m in re.finditer(r"/data/agentguard/llm\.key", ssh)]
    assert at and all(ssh[i - 6:i] == "ls -l " for i in at)
    seq = [l.split()[0] for l in recorded(rec, "all")]
    assert seq[-3:] == ["demo-python", "ssh", "ssh"]                 # supervisor.log, slog2 after the screens
    assert "supervisor.log" in recorded(rec, "ssh")[-2] and "supervisor.log" not in recorded(rec, "ssh")[0]


def test_target_passes_demo_failure_on(repo, fake_qnx):
    fake = Path(repo[1]["PATH"].split(":")[0])
    write_exec(fake / "demo-python", RECORD + '[ "$1" = -c ] && exec "$REAL_PYTHON" "$@"; exit 1\n')
    p = host_run(repo, "test-target.sh", env={"TARGET_PORT": str(fake_qnx)})
    assert p.returncode == 1 and "exited with 1" in p.stdout
    assert recorded(repo[2], "ssh")[-1].startswith("-o") and "slog2info" in recorded(repo[2], "ssh")[-1]


def test_run_bench(repo):
    r, _, rec = repo
    p = host_run(repo, "run-bench.sh", "20")
    assert p.returncode == 0, p.stdout + p.stderr
    (out,) = (r / "bench/results").iterdir()
    ssh = [s.rsplit(" ", 3)[-3:] for s in recorded(rec, "ssh")]
    assert ssh == [["/data/agentguard/bench.sh", "R1", "20"], ["/data/agentguard/bench.sh", "R2", "20"],
                   ["/data/agentguard/bench.sh", "R4", "20"]]
    py = demo_calls(rec)
    assert py[0] == "host/load_gen.py --port 7777 --rate 200 --seconds 15 --wait 10 --json %s/load_gen.json" % out.relative_to(r)
    assert py[1] == "bench/plot.py %s" % out.relative_to(r)
    (scp,) = recorded(rec, "scp")
    files = ["root@127.0.0.1:/data/agentguard/bench/%s.%s" % (n, e) for n in ("R1", "R2", "R4") for e in ("csv", "txt")]
    assert scp.split()[-7:] == files + ["%s/" % out.relative_to(r)]
    seq = recorded(rec, "all")
    assert seq.index("marker") < next(i for i, l in enumerate(seq) if "load_gen.py" in l)   # new agentd first
    assert "agentd started" in (out / "bench-R4.log").read_text()


def test_run_bench_without_load_leaves_r4_out(repo):
    r, _, rec = repo
    p = host_run(repo, "run-bench.sh", "20", env={"FAKE_LG_FAIL": "1"})
    assert p.returncode == 1 and "R4 is left out" in p.stderr
    (scp,) = recorded(rec, "scp")
    assert "R4" not in scp and "R2.csv" in scp
    assert any(c.startswith("bench/plot.py") for c in demo_calls(rec))      # R1 and R2 still plotted


@pytest.mark.parametrize("args", [("10",), ("x",), ("-5",)])
def test_run_bench_refuses_bad_seconds(repo, args):
    p = host_run(repo, "run-bench.sh", *args)
    assert p.returncode == 2 and recorded(repo[2], "ssh") == []


def test_run_bench_r4_failure(repo):
    p = host_run(repo, "run-bench.sh", "20", env={"FAKE_SSH_FAIL_ON": "bench.sh R4"})
    assert p.returncode == 1 and "did not start agentd" in p.stderr
    assert not any("load_gen" in c for c in demo_calls(repo[2]))
    assert recorded(repo[2], "scp") == [] and not any("plot.py" in c for c in demo_calls(repo[2]))
