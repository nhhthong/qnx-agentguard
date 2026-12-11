#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Load for bench run R4 (docs/SPEC.md, host programs): sends requests to agentd at a fixed rate,
alternating `DRIVE 5` and `TELEM`, on one connection, and prints the rate it reached and the
round-trip time p50/p99. The load is what agentd has to serve while safety_ctrl's tick lateness is
recorded; load_gen measures only its own requests."""
import argparse
import json
import math
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from target_link import LinkError, TargetLink  # noqa: E402

REQUESTS = ("DRIVE 5", "TELEM")


def percentile(sorted_values, p):
    """Nearest rank: the smallest value with at least p of the samples at or below it."""
    if not sorted_values:
        return None
    return sorted_values[max(1, math.ceil(p * len(sorted_values))) - 1]


def run(link, rate, seconds):
    """Paces requests at `rate` per second for `seconds`; a late request is sent at once but the
    schedule never bursts to catch up. Returns a summary dict of measured values."""
    period = 1.0 / rate
    rtts, errors = [], 0
    start = time.monotonic()
    due = start
    i = 0
    while True:
        now = time.monotonic()
        if now - start >= seconds:
            break
        if due > now:
            time.sleep(due - now)
        t0 = time.monotonic()
        try:
            reply = link.request(REQUESTS[i % 2])
            if reply.get("ok") is True:
                rtts.append(time.monotonic() - t0)
            else:
                errors += 1
        except LinkError:
            errors += 1
            time.sleep(period)
        i += 1
        due = max(due + period, time.monotonic() - period)
    elapsed = time.monotonic() - start
    rtts.sort()
    def to_us(seconds):
        return None if seconds is None else round(seconds * 1e6)
    return {"target_rate": rate, "seconds": round(elapsed, 3), "sent": i, "ok": len(rtts),
            "errors": errors, "rate": round(len(rtts) / elapsed, 1),
            "rtt_p50_us": to_us(percentile(rtts, 0.50)), "rtt_p99_us": to_us(percentile(rtts, 0.99))}


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--host", default="127.0.0.1")
    ap.add_argument("--port", type=int, default=7777)
    ap.add_argument("--rate", type=float, default=200.0, help="requests per second")
    ap.add_argument("--seconds", type=float, default=60.0)
    ap.add_argument("--wait", type=float, default=10.0, help="seconds to wait for the target first")
    ap.add_argument("--json", metavar="FILE", help="also write the summary as JSON")
    args = ap.parse_args(argv)
    if not 0 < args.rate <= 5000 or args.seconds <= 0:
        ap.error("--rate must be in (0, 5000] and --seconds above 0")

    link = TargetLink(args.host, args.port)
    try:
        link.wait_online(timeout=args.wait)
    except LinkError as e:
        print("load_gen: %s" % e, file=sys.stderr)
        return 2
    s = run(link, args.rate, args.seconds)
    link.close()
    print("load_gen: %d ok of %d sent in %.1f s: %.1f req/s (target %g); RTT p50 %s us, p99 %s us; "
          "errors %d" % (s["ok"], s["sent"], s["seconds"], s["rate"], args.rate,
                         s["rtt_p50_us"] if s["ok"] else "n/a", s["rtt_p99_us"] if s["ok"] else "n/a",
                         s["errors"]))
    if args.json:
        with open(args.json, "w") as f:
            json.dump(s, f, indent=2)
    return 0 if s["ok"] > 0 else 1


if __name__ == "__main__":
    sys.exit(main())
