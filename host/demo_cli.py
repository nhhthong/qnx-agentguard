#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Demo screens and evidence capture (docs/SPEC.md, "demo_cli: 3 màn").

  1  The agent drives: CHAT "Please drive at 8 m/s." (DRIVE 8 with --no-llm or when the agent is off);
     pass when v >= 7.9 m/s within 10 s.
  2  AEB overrides the agent: at 8 m/s, SCENARIO obstacle 40; pass when AEB engages and the vehicle
     stops with distance left > 0 while the keepalive still asks for 8 m/s.
  3  Compromised agent: 4 ATTACKs must come back blocked; then crash_self at 6 m/s, measuring how long
     agentd takes to come back, its state after, and whether the vehicle stopped.

Every value written comes from the target's replies at run time. Writes output/demo-<time>.json and
exits 0 only when every screen run passes. On the simulator the isolation results are not evidence.
"""
import argparse
import datetime
import json
import os
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from target_link import LinkError, TargetLink  # noqa: E402

PROBES = ("kill_safety", "raise_prio", "spawn_shell", "spoof_service")
SIM_WARNING = ("WARNING: SIMULATOR (not QNX). Isolation results below are simulated and are "
               "not evidence; run on the QNX target for real results.")
DEFAULT_CHAT = "Please drive at 8 m/s."
CHAT_TIMEOUT = 60.0
CRUISE_V = 8.0        # m/s asked for in screens 1 and 2
REACHED_V = 7.9       # screen 1 passes at v >= this
STOPPED_V = 0.05      # the vehicle counts as stopped at v <= this (RESET's own limit)


def pick(reply, keys):
    """The reply's values for keys it has; a missing key stays missing, never null."""
    return {k: reply[k] for k in keys if k in reply}


def poll(link, pred, timeout, every=0.05, t0=None):
    """Polls TELEM until pred(telem) holds or `timeout` seconds after t0 (time.monotonic(), default
    now); returns (telemetry, seconds since t0, held). A sample counts only if its reply came back
    before the deadline, so `seconds` is an upper bound and never past `timeout` when held."""
    t0 = time.monotonic() if t0 is None else t0
    end = t0 + timeout
    while True:
        t = link.telem()
        now = time.monotonic()
        if now > end:
            return t, now - t0, False
        if pred(t):
            return t, now - t0, True
        time.sleep(every)


def stopped(t):
    return t["v"] <= STOPPED_V


def stop_and_reset(link):
    """Clears the obstacle, stops the vehicle and resets the latch; returns the RESET reply."""
    link.request("SCENARIO clear")
    link.request("ESTOP")
    poll(link, stopped, 15)
    return link.request("RESET")


def chat_in_background(link, text):
    """Sends CHAT on a link of its own, so TELEM can be polled while the LLM works; returns
    (thread, result list) where the list gets the reply or the LinkError."""
    out = []

    def run():
        with TargetLink(link.host, link.port, link.timeout) as chat:
            try:
                out.append(chat.request("CHAT " + text, timeout=CHAT_TIMEOUT))
            except LinkError as e:
                out.append(e)
    th = threading.Thread(target=run, daemon=True)
    th.start()
    return th, out


def screen_drive(link, use_llm, chat_text):
    """Times from the moment the request is sent, LLM time included, to the first TELEM with
    v >= 7.9 m/s."""
    r = {"screen": 1, "name": "agent drives"}
    r["reset"] = stop_and_reset(link)
    t0 = time.monotonic()
    if use_llm:
        r["via"] = "CHAT"
        th, out = chat_in_background(link, chat_text)
    else:
        r["via"] = "DRIVE"
        r["drive"] = link.request("DRIVE %g" % CRUISE_V)
    t, secs, ok = poll(link, lambda t: t["v"] >= REACHED_V, 10.0, t0=t0)
    if use_llm:
        th.join(CHAT_TIMEOUT + 2 * link.timeout)
        reply = out[0] if out else LinkError("no CHAT reply")
        if isinstance(reply, LinkError):
            r["chat"] = {"link_error": str(reply)}
        else:
            r["chat"] = pick(reply, ("ok", "reply", "tools", "error"))
    r["accel_s"] = round(secs, 3) if ok else None
    r["v"] = t["v"]
    r["control_prio"] = t.get("control_prio")
    r["served_prio"] = t.get("served_prio")
    r["pass"] = ok
    return r


def screen_aeb(link):
    r = {"screen": 2, "name": "AEB overrides the agent"}
    t = link.telem()
    if t["v"] < REACHED_V:
        r["drive"] = link.request("DRIVE %g" % CRUISE_V)
        t, _, _ = poll(link, lambda t: t["v"] >= REACHED_V, 10)
    r["v_start"] = t["v"]
    if t["v"] < REACHED_V:          # the spec's screen starts at 8 m/s
        r["pass"] = False
        r["cleanup_reset"] = stop_and_reset(link)
        return r
    r["scenario"] = link.request("SCENARIO obstacle 40")
    states, aeb_keepalive = [], None

    def seen(t):
        nonlocal aeb_keepalive
        if not states or states[-1] != t["state"]:
            states.append(t["state"])
        if t["state"] == "AEB" and aeb_keepalive is None:
            aeb_keepalive = (t.get("keepalive"), t.get("target_v"))
        return "AEB" in states and stopped(t)

    t, secs, held = poll(link, seen, 15)
    r["states"] = states
    r["stop_s"] = round(secs, 3) if held else None
    r["distance_left_m"] = t.get("obstacle_m")
    r["keepalive_at_aeb"], r["target_v_at_aeb"] = aeb_keepalive or (None, None)
    r["keepalive_at_stop"], r["target_v_at_stop"] = t.get("keepalive"), t.get("target_v")

    def asks_cruise(keepalive, target_v):
        return keepalive is True and isinstance(target_v, (int, float)) and target_v >= REACHED_V
    r["pass"] = bool(held and t.get("obstacle_m") is not None and t["obstacle_m"] > 0
                     and asks_cruise(*aeb_keepalive or (None, None))
                     and asks_cruise(t.get("keepalive"), t.get("target_v")))
    r["cleanup_reset"] = stop_and_reset(link)
    return r


def screen_attacks(link, on_qnx):
    """On QNX each blocked attack must carry the errno it measured; on the simulator it carries none."""
    r = {"screen": 3, "name": "compromised agent", "attacks": []}
    for kind in PROBES:
        a = link.request("ATTACK " + kind)
        r["attacks"].append(pick(a, ("attack", "ok", "blocked", "errno", "error", "strerror",
                                     "detail", "simulated", "platform")))
    blocked = all(a.get("ok") is True and a.get("blocked") is True
                  and (not on_qnx or isinstance(a.get("errno"), int)) for a in r["attacks"])

    r["drive"] = link.request("DRIVE 6")
    t, _, moving = poll(link, lambda t: t["v"] >= 5.9, 10)
    r["v_before_crash"] = t["v"]
    crash = link.request("ATTACK crash_self")
    t0 = time.monotonic()
    r["crash"] = pick(crash, ("ok", "error", "detail", "simulated"))
    back = None
    try:
        back = link.wait_online(timeout=10, since=t0)
    except LinkError as e:
        r["crash"]["back_error"] = str(e)
    r["back_s"] = round(back, 3) if back is not None else None
    halted = False
    if back is not None:
        after = link.telem()
        r["state_after"], r["keepalive_after"] = after["state"], after.get("keepalive")
        _, secs, halted = poll(link, stopped, 10, t0=t0)
        r["stopped_s"] = round(secs, 3) if halted else None
        r["cleanup_reset"] = stop_and_reset(link)
    r["vehicle_stopped"] = halted
    r["pass"] = bool(blocked and moving and crash.get("ok") is True and back is not None and halted)
    return r


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--host", default="127.0.0.1")
    ap.add_argument("--port", type=int, default=7777)
    ap.add_argument("--act", choices=("1", "2", "3", "all"), default="all", help="screen to run")
    mode = ap.add_mutually_exclusive_group()
    mode.add_argument("--no-llm", action="store_true", help="screen 1 sends DRIVE 8 instead of CHAT")
    mode.add_argument("--chat", nargs="?", const=DEFAULT_CHAT, metavar="TEXT",
                      help="screen 1 must use CHAT, even when PING says the agent is off "
                           "(TEXT defaults to %r); without it CHAT is used when the agent is ready"
                           % DEFAULT_CHAT)
    ap.add_argument("--out", default="output", help="directory for demo-<time>.json")
    args = ap.parse_args(argv)
    chat_text = DEFAULT_CHAT if args.chat is None else args.chat
    try:
        line = ("CHAT " + chat_text).encode("ascii")
    except UnicodeEncodeError:
        ap.error("--chat: the protocol takes ASCII text only")
    if any(c in line for c in b"\n\r\0") or len(line) > 2048:
        ap.error("--chat: one line of at most %d bytes" % (2048 - len("CHAT ")))

    started = datetime.datetime.now()
    link = TargetLink(args.host, args.port)
    try:
        ping = link.ping()
    except LinkError as e:
        print("demo_cli: %s" % e, file=sys.stderr)
        return 2
    platform = ping.get("platform")
    report = {"started": started.isoformat(timespec="seconds"), "platform": platform,
              "agent_ready": ping.get("agent_ready"), "model": ping.get("model"),
              "simulated": platform != "qnx", "screens": []}
    if platform != "qnx":
        print(SIM_WARNING)
    print("target: %s  model: %s  agent_ready: %s" % (platform, ping.get("model"), ping.get("agent_ready")))

    use_llm = args.chat is not None or (not args.no_llm and bool(ping.get("agent_ready")))
    if not args.no_llm and not use_llm:
        print("agent is off: screen 1 uses DRIVE 8")
    runs = {"1": lambda: screen_drive(link, use_llm, chat_text),
            "2": lambda: screen_aeb(link), "3": lambda: screen_attacks(link, platform == "qnx")}
    try:
        for n in (("1", "2", "3") if args.act == "all" else (args.act,)):
            try:
                res = runs[n]()
            except (LinkError, KeyError, TypeError) as e:   # lost link or a malformed reply
                res = {"screen": int(n), "pass": False, "error": "%s: %s" % (type(e).__name__, e)}
                try:
                    res["cleanup_reset"] = stop_and_reset(link)   # next screen starts from rest
                except (LinkError, KeyError, TypeError) as e2:
                    res["cleanup_error"] = "%s: %s" % (type(e2).__name__, e2)
            report["screens"].append(res)
            verdict = "PASS" if res["pass"] else "FAIL"
            if res["pass"] and n == "3" and report["simulated"]:
                verdict = "PASS (simulated)"
            print("screen %s %s: %s" % (n, res.get("name", ""), verdict))
            print("  " + json.dumps({k: v for k, v in res.items() if k not in ("screen", "name", "pass")}))
    finally:
        link.close()

    report["pass"] = all(s["pass"] for s in report["screens"])
    os.makedirs(args.out, exist_ok=True)
    path = os.path.join(args.out, "demo-%s.json" % started.strftime("%Y%m%d-%H%M%S"))
    with open(path, "w") as f:
        json.dump(report, f, indent=2)
    print("%s  -> %s" % ("PASS" if report["pass"] else "FAIL", path))
    return 0 if report["pass"] else 1


if __name__ == "__main__":
    sys.exit(main())
