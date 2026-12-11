# SPDX-License-Identifier: MIT
"""load_gen.py against agsim -m, and bench/plot.py on fixture CSVs (T-22)."""
import json
import os
import re
import shutil
import subprocess
import sys

import pytest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
LOAD_GEN = os.path.join(ROOT, "host", "load_gen.py")
PLOT = os.path.join(ROOT, "bench", "plot.py")
FIXTURES = os.path.join(os.path.dirname(__file__), "fixtures", "bench")


def test_load_gen_reaches_rate(agsim, tmp_path):
    out = tmp_path / "load.json"
    p = subprocess.run([sys.executable, LOAD_GEN, "--port", str(agsim), "--rate", "200",
                        "--seconds", "2", "--json", str(out)], capture_output=True, text=True, timeout=30)
    assert p.returncode == 0, p.stderr
    m = re.search(r"(\d+) ok of (\d+) sent in [\d.]+ s: ([\d.]+) req/s \(target 200\); "
                  r"RTT p50 (\d+) us, p99 (\d+) us; errors 0", p.stdout)
    assert m, p.stdout
    assert float(m.group(3)) >= 180, p.stdout               # close to 200/s on one connection
    s = json.loads(out.read_text())
    assert s["ok"] == int(m.group(1)) and s["errors"] == 0 and s["rtt_p50_us"] <= s["rtt_p99_us"]


def test_load_gen_dead_target(tmp_path):
    from conftest import free_port
    p = subprocess.run([sys.executable, LOAD_GEN, "--port", str(free_port()), "--wait", "0.3",
                        "--seconds", "1"], capture_output=True, text=True, timeout=30)
    assert p.returncode == 2 and "not back within" in p.stderr


def run_plot(d):
    return subprocess.run([sys.executable, PLOT, str(d)], capture_output=True, text=True, timeout=60)


@pytest.fixture
def results(tmp_path):
    for f in ("R1.csv", "R2.csv"):
        shutil.copy(os.path.join(FIXTURES, f), tmp_path / f)
    return tmp_path


def test_plot_results_md(results):
    (results / "load_gen.json").write_text(json.dumps({"rate": 199.5, "target_rate": 200}))
    p = run_plot(results)
    assert p.returncode in (0, 1) and "wrote" in p.stdout        # 1 only when matplotlib is absent
    md = (results / "results.md").read_text()
    # R1: values 10..59, 4 ticks each; R2: 98 values 101..200 without 140 and 180, plus 2 x 2500
    assert "| R1 | safety_ctrl at FIFO 80, no other load | 200 | 34 | 59 | 59 | 0 | 0.000 |" in md
    assert re.search(r"\| R2 \| [^|]+ \| 100 \| 151 \| 2500 \| 2500 \| 2 \| 2\.000 \|", md)
    assert re.search(r"\| R4 \| [^|]+199\.5 requests/s reached \(target 200\) \| missing \|", md)
    assert "R1 has misses" not in md
    assert "R4: missing, left out" in p.stderr
    assert md.startswith("# safety_ctrl tick lateness")
    assert "R3" not in md and not re.search(r"\b(SCHED_RR|Linux|faster|slower)\b|(better|worse) than", md)


def test_plot_png(results):
    pytest.importorskip("matplotlib")                     # CI installs host/requirements.txt
    p = run_plot(results)
    assert p.returncode == 0, p.stderr
    png = (results / "lateness.png").read_bytes()
    assert png.startswith(b"\x89PNG") and len(png) > 5000
    sys.path.insert(0, os.path.dirname(PLOT))
    import plot
    fig = plot.build_figure([("R1", [10, 50, 3000])])
    ax = fig.axes[0]
    assert ax.get_xscale() == "log"
    assert any(list(line.get_xdata()) == [2000, 2000] for line in ax.get_lines())   # deadline line
    assert ax.get_lines()[0].get_ydata()[-1] == 1.0                                 # CDF ends at 1


@pytest.mark.parametrize("content,why", [("", "bad header"), ("tick,lateness_us\n", "empty"),
                                         ("tick,lateness_us\n1,x\n", "bad value"),
                                         ("tick,lateness_us\n1\n", "bad row")])
def test_plot_bad_csv_reported(tmp_path, content, why):
    (tmp_path / "R1.csv").write_text(content)
    p = run_plot(tmp_path)
    assert p.returncode == 1 and "no run has data" in p.stderr
    md = (tmp_path / "results.md").read_text()
    assert re.search(r"\| R1 \| [^|]+ \| %s" % why, md), md
    assert not (tmp_path / "lateness.png").exists()


def test_plot_r1_misses_flagged(tmp_path):
    (tmp_path / "R1.csv").write_text("tick,lateness_us\n1,100\n2,2001\n")
    run_plot(tmp_path)
    md = (tmp_path / "results.md").read_text()
    assert "| 2 | 100 | 2001 | 2001 | 1 | 50.000 |" in md and "R1 has misses" in md
