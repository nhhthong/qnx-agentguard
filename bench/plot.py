#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Summarises a bench run directory (docs/SPEC.md, tier 4): reads R1.csv, R2.csv and R4.csv
(`tick,lateness_us`, written by safety_ctrl -o) and writes results.md (p50, p99, max, misses and %
per run) and lateness.png (CDF, log axis, 2 ms deadline line).

These are safety_ctrl's own tick lateness figures: how late this project's control loop woke up.
They are not a performance figure for QNX and are not compared with another scheduler or OS.
Every number comes from the CSVs; a missing or empty CSV is reported as such, never as zeros."""
import argparse
import csv
import json
import math
import os
import sys

DEADLINE_US = 2000      # a tick later than this is a miss (AG_DEADLINE_MISS_US)
RUNS = (("R1", "safety_ctrl at FIFO 80, no other load"),
        ("R2", "safety_ctrl at FIFO 80, cpu_hog -n 2 -p 50 -b 45 -s 5 running"),
        ("R4", "safety_ctrl at FIFO 80, agentd serving load_gen.py"))


def read_run(path):
    """Returns (list of lateness_us, None) or (None, reason)."""
    if not os.path.exists(path):
        return None, "missing"
    values = []
    try:
        with open(path, newline="") as f:
            rows = csv.reader(f)
            if next(rows, None) != ["tick", "lateness_us"]:
                return None, "bad header"
            for row in rows:
                if len(row) != 2:
                    return None, "bad row %d" % (len(values) + 2)
                values.append(int(row[1]))
    except ValueError as e:
        return None, "bad value (%s)" % e
    return (values, None) if values else (None, "empty")


def percentile(sorted_values, p):
    """Nearest rank over every tick."""
    return sorted_values[max(1, math.ceil(p * len(sorted_values))) - 1]


def stats(values):
    v = sorted(values)
    misses = sum(1 for x in v if x > DEADLINE_US)
    return {"ticks": len(v), "p50": percentile(v, 0.50), "p99": percentile(v, 0.99), "max": v[-1],
            "misses": misses, "miss_pct": 100.0 * misses / len(v)}


def load_gen_rate(d):
    """The rate load_gen.py reached in this run, from its --json file in the run directory."""
    try:
        with open(os.path.join(d, "load_gen.json")) as f:
            s = json.load(f)
        return "%s requests/s reached (target %s)" % (s["rate"], s["target_rate"])
    except (OSError, ValueError, KeyError, TypeError):
        return "load rate not recorded (no load_gen.json)"


def write_md(path, results, source):
    lines = ["# safety_ctrl tick lateness", "",
             "Source: `%s`. Lateness is how long after its 10 ms period each tick of safety_ctrl's "
             "control loop started; a tick later than %d us counts as a miss. Percentiles are nearest "
             "rank over every tick in the CSV. These figures describe this project's control loop "
             "only; they are not a QNX performance figure and compare nothing with another scheduler "
             "or OS." % (source, DEADLINE_US), "",
             "| Run | Configuration | Ticks | p50 (us) | p99 (us) | max (us) | Misses > 2 ms | Misses % |",
             "| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |"]
    for name, desc, s, why in results:
        if s is None:
            lines.append("| %s | %s | %s | | | | | |" % (name, desc, why))
        else:
            lines.append("| %s | %s | %d | %d | %d | %d | %d | %.3f |" % (
                name, desc, s["ticks"], s["p50"], s["p99"], s["max"], s["misses"], s["miss_pct"]))
    r1 = next((s for name, _, s, _ in results if name == "R1"), None)
    if r1 and r1["misses"]:
        lines += ["", "R1 has misses with no load: check the host's own load before using these "
                      "figures."]
    with open(path, "w") as f:
        f.write("\n".join(lines) + "\n")


def build_figure(data):
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    fig, ax = plt.subplots(figsize=(7, 4))
    for name, values in data:
        v = sorted(max(1, x) for x in values)      # log axis: 0 us drawn at 1 us
        ax.step(v, [(i + 1) / len(v) for i in range(len(v))], where="post", label=name)
    ax.axvline(DEADLINE_US, color="red", linestyle="--", label="2 ms deadline")
    ax.set_xscale("log")
    ax.set_xlabel("tick lateness (us, log scale)")
    ax.set_ylabel("fraction of ticks")
    ax.set_title("safety_ctrl tick lateness (CDF)")
    ax.legend()
    fig.tight_layout()
    return fig


def write_png(path, data):
    import matplotlib.pyplot as plt
    fig = build_figure(data)
    fig.savefig(path, dpi=120)
    plt.close(fig)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("dir", help="bench/results/<time>/ holding R1.csv, R2.csv, R4.csv")
    args = ap.parse_args(argv)
    results, data = [], []
    for name, desc in RUNS:
        if name == "R4":
            desc += ", " + load_gen_rate(args.dir)
        values, why = read_run(os.path.join(args.dir, name + ".csv"))
        results.append((name, desc, stats(values) if values else None, why))
        if values:
            data.append((name, values))
        else:
            print("plot.py: %s: %s, left out" % (name, why), file=sys.stderr)
    write_md(os.path.join(args.dir, "results.md"), results, args.dir)
    print("plot.py: wrote %s" % os.path.join(args.dir, "results.md"))
    if not data:
        print("plot.py: no run has data; no plot", file=sys.stderr)
        return 1
    try:
        write_png(os.path.join(args.dir, "lateness.png"), data)
    except ImportError:
        print("plot.py: matplotlib is not installed (pip install -r host/requirements.txt); no plot",
              file=sys.stderr)
        return 1
    print("plot.py: wrote %s" % os.path.join(args.dir, "lateness.png"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
