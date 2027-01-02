"""Summarize Miyabi MAP profiles, matching BFS metrics by job and stdout."""
import csv
import gzip
import json
import re
import statistics
import xml.etree.ElementTree as ET
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2] / "docs/results/miyabi-c-profile"
OUT = ROOT / "derived/maps"
COUNTS = "state_count edges duplicate_edges extra_turn_edges terminal_states bfs_depth".split()


def read_profile(path, logs):
    with gzip.open(path) as stream:
        root = ET.parse(stream).getroot()
    a = root.attrib
    p = int(a["targetProcs"])
    job, repeat = re.search(r'_(\d+\.opbs)_(\d+)\.map$', path.name).groups()
    args = a["commandLine"].split()
    experiment = args[args.index("--experiment") + 1]
    game = Path(a["target"]).name.removesuffix("_ygm")
    board = "-".join(args[args.index(a["target"])+1:][:2])
    stdout = dict(line.text.split("=", 1) for line in root.findall(".//text[@channel='stdout']")
                  if line.text and "=" in line.text)
    elapsed = float(stdout["elapsed_seconds"])
    row = dict(experiment=experiment, game=game, board=board, ranks=p,
               profile=str(path.relative_to(ROOT)), job=job, repeat=repeat, host=a["launchHost"],
               timestamp=a["timestamp"], nodes=int(a["nodes"]), command=a["commandLine"],
               **{k: int(stdout[k]) for k in COUNTS}, bfs_ms=elapsed*1000,
               map_runtime_max_ms=float(root.find(".//metric[@name='runtime_ms']").get("max")))
    setup = next(x.text for x in root.findall(".//text[@channel='stderr']")
                 if x.text and "[setup]" in x.text)
    row["setup"] = setup
    calls = {}
    for entry in root.findall(".//metric_bundle[@bundle_name='mpi_call_metrics']/metric_bundle_entry"):
        if entry.get("name").startswith("MPI_"):
            calls[entry.get("name")] = {m.get("name"): float(m.get("sum")) for m in entry.findall("metric")}
    if not calls:
        raise ValueError(path)
    sends = [v for k, v in calls.items() if k in ("MPI_Isend", "MPI_Issend")]
    n = int(sum(v["num_calls"] for v in sends))
    size = int(sum(v["bytes_sent"] for v in sends))
    row.update(send_calls=n, send_bytes=size, bytes_per_send=size/n if n else None,
               send_ms_per_rank=sum(v["time_secs"] for v in sends)*1000/p,
               allreduce_ms_per_rank=calls["MPI_Allreduce"]["time_secs"]*1000/p,
               mpi_listed_ms_per_rank=sum(v["time_secs"] for v in calls.values())*1000/p)
    if experiment == "miyabi-c-profile":
        (source, data), = [(f, j) for f, j in logs if j["launch"]["job_id"] == job
                           and j["environment"]["rank_count"] == p
                           and abs(j["result"]["elapsed_seconds"] - elapsed) < 1e-9]
        comm = data["communication"]
        if (data["status"] != "completed" or data["board"]["game"] != game
                or any(data["result"][k] != row[k] for k in COUNTS)
                or comm["ygm_isend_bytes"] != size or comm["ygm_isend_count"] != n):
            raise ValueError(f"Inconsistent profile and JSON: {path}")
        t = data["execution_time_breakdown"]
        if p > 1:
            row["expanded_sync_r"] = statistics.correlation(
                [r["expanded_states"] for r in data["ranks"]],
                [r["execution_time_breakdown"]["synchronization_seconds"] for r in data["ranks"]])
        row.update(log=str(source.relative_to(ROOT)), **{k: v for k, v in comm.items()
                   if k.startswith("candidates_")}, async_count=comm["ygm_async_count"],
                   other_rank_pct=100*(1-comm["candidates_same_rank"]/row["edges"]),
                   imbalance=data["load_imbalance"]["imbalance_ratio"],
                   idle_ranks=sum(r["expanded_states"] == 0 for r in data["ranks"]),
                   overhead_pct=data["communication_overhead"]["overhead_percent"],
                   **{k.removesuffix("_seconds")+"_ms": v*1000 for k, v in t.items()})
    return row


def write(name, rows):
    with (OUT / name).open("w", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=list(dict.fromkeys(k for r in rows for k in r)),
                                lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)


def main():
    logs = [(f, json.loads(f.read_text())) for f in ROOT.glob("*/*/*.json")]
    rows = [read_profile(f, logs) for f in sorted(ROOT.rglob("*.map"))]
    matched = [r["log"] for r in rows if "log" in r]
    if len(set(matched)) != len(matched):
        raise ValueError("Duplicate JSON match")
    for path, data in logs:
        if str(path.relative_to(ROOT)) not in matched:
            print("JSON only, excluded:", path, data["result"]["elapsed_seconds"])
    groups = defaultdict(list)
    for r in rows:
        groups[r["experiment"], r["game"], r["board"], r["nodes"], r["ranks"]].append(r)
    summary = []
    for key, runs in sorted(groups.items()):
        times = [r["bfs_ms"] for r in runs]
        s = dict(zip(("experiment", "game", "board", "nodes", "ranks"), key))
        s.update(runs=len(runs), bfs_min_ms=min(times), bfs_max_ms=max(times))
        for k, value in runs[0].items():
            if k not in s and any(isinstance(r[k], (float, int)) for r in runs):
                s[k] = statistics.median(r[k] for r in runs)
        baseline = groups.get((*key[:-1], 1))
        if baseline:
            speed = statistics.median(r["bfs_ms"] for r in baseline)/s["bfs_ms"]
            s.update(speedup=speed, efficiency_pct=100*speed/key[-1])
        summary.append(s)
    OUT.mkdir(parents=True, exist_ok=True)
    write("runs.csv", rows)
    write("summary.csv", summary)


if __name__ == "__main__":
    main()
