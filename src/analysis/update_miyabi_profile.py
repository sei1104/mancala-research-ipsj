"""Refresh the existing offline dashboard after analyze_miyabi_maps and plot_mpi_calls."""
import csv
import json
import re
from collections import defaultdict
from pathlib import Path
from statistics import median

from analyze_miyabi_maps import ROOT, OUT

HTML = ROOT.parents[1] / "miyabi-c-profile.html"
FUNCTIONS = ("Isend", "Allreduce", "Barrier", "Irecv", "Issend", "Reduce")


def read_csv(path):
    with path.open(newline="") as stream:
        yield from csv.DictReader(stream)


def metrics(group):
    times = [float(x["us_per_call"]) for x in group if x["us_per_call"]]
    values = [median(float(x[key]) for x in group)
              for key in ("ms_per_rank", "max_rank_ms", "total_calls")]
    return values + ([median(times), min(times), max(times)] if times else [None]*3)


def main():
    calls = defaultdict(list)
    for path in (ROOT / "figures").glob("*/csv/*_calls.csv"):
        for x in read_csv(path):
            calls[Path(x["file"]).name, x["function"]].append(x)
    mpi_times = defaultdict(list)
    profiles = defaultdict(list)
    for x in read_csv(OUT / "runs.csv"):
        if x["experiment"] == ROOT.name and x["nodes"] == "1":
            mpi_times[x["game"], x["board"], x["ranks"]].append(
                float(x["communication_ms"]) + float(x["synchronization_ms"]))
            profiles[x["game"], x["board"], x["ranks"]].append(Path(x["profile"]).name)
    rows = []
    for x in read_csv(OUT / "summary.csv"):
        if x["experiment"] != ROOT.name or x["nodes"] != "1":
            continue
        game, board, rank = x["game"], x["board"], x["ranks"]
        files = profiles[game, board, rank]
        if len(files) != int(x["runs"]):
            raise ValueError(f"Inconsistent runs for {game} {board} {rank}")
        functions = []
        for name in FUNCTIONS:
            group = []
            for file in files:
                matches = calls[file, "MPI_" + name]
                if len(matches) != 1:
                    raise ValueError(f"Check plot_mpi_calls.py output for {file} MPI_{name}")
                group.extend(matches)
            functions.append(metrics(group))
        compute = [float(x[k + "_ms"]) for k in ("state_generation", "encoding", "duplicate_detection")]
        compute.append(float(x["initialization_ms"]) + float(x["other_ms"]))
        rows.append(dict(r=game.removeprefix("mancala_"), b=f"({board.replace('-', ', ')})",
                         p=rank, c=compute, mpi=median(mpi_times[game, board, rank]),
                         f=functions, **{k: float(x[k]) if x[k] else None for k in
                                        ("state_count", "speedup", "bfs_ms", "efficiency_pct", "runs")}))
    if not rows:
        raise ValueError("No single-node profiles")
    runs = sum(map(len, profiles.values()))
    charts = 3*len({x["r"] for x in rows}) + 5*len({(x["r"], x["b"]) for x in rows}) + len(rows)
    html = HTML.read_text()
    for pattern, replacement in [
        (r"^const rows=.*;$", f"const rows={json.dumps(rows, allow_nan=False)};"),
        (r"\d+ 条件　/　MAP \d+ 件", f"{len(rows)} 条件　/　MAP {runs} 件"),
        (r"対応する \d+ 件を集計。.*?時間・回数", f"対応する {runs} 件を集計。時間・回数"),
        (r"全 \d+ 図", f"全 {charts} 図"),
    ]:
        html, count = re.subn(pattern, lambda _: replacement, html, flags=re.M)
        if count != 1:
            raise ValueError(pattern)
    HTML.write_text(html)


if __name__ == "__main__":
    main()
