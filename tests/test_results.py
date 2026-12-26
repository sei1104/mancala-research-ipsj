"""Run with python3 tests/test_results.py [build/bin]."""
import json
import math
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
BIN = Path(sys.argv[1] if len(sys.argv) > 1 else ROOT / "build/bin").resolve()


CASES = (("mancala_basic", 2, 1), ("mancala_basic", 2, 4), ("kalah", 2, 1))
RANKS = (0, 1, 2)  # 0 denotes the sequential executable.


def check(root, game, m, n):
    args = [str(m), str(n)]
    folder = root / "trial" / game / f"{m}-{n}"
    records = []
    states = []
    for ranks in RANKS:
        prefix = root / f"states-{game}-{m}-{n}-{ranks}"
        cmd = [BIN / (game + "_bfs"), *args]
        if ranks:
            cmd = ["mpirun", "-n", str(ranks), BIN / (game + "_ygm"), *args]
            cmd.append("--metrics")
        if ranks or game == "kalah":
            cmd.extend(["--dump-states", prefix])
        cmd.extend(["--experiment", "trial"])
        before = set(folder.glob("*"))
        proc = subprocess.run(cmd, env=dict(os.environ, MANCALA_RESULTS_DIR=str(root)),
                              check=True, timeout=60, stderr=subprocess.PIPE, text=True)
        path, = set(folder.glob("*")) - before
        assert path.suffix == ".json"
        run = json.loads(path.read_text())
        assert "experiment_id" not in run and "run_id" not in run
        assert run["board"]["game"] == run["board"]["rule"] == game
        assert run["program"] == game + ("_ygm" if ranks else "_bfs")
        result = run["result"]
        records.append({k: v for k, v in result.items() if k != "elapsed_seconds"})
        if ranks or game == "kalah":
            lines = [line for f in root.glob(prefix.name + "*.txt")
                     for line in f.read_text().splitlines()]
            assert len(lines) == len(set(lines)) == result["state_count"]
            states.append(set(lines))
        if ranks:
            assert run["output"]["metrics"] is True
            lines = proc.stderr.splitlines()
            assert [line for line in lines if line.startswith("depth=")] == [
                f"depth={layer['depth']} frontier={layer['frontier']}"
                for layer in run["layers"]]
            for rank in run["ranks"]:
                prefix_text = f"rank={rank['rank']} expanded={rank['expanded_states']} "
                assert any(line.startswith(prefix_text) and "layer_sync_seconds=" in line
                           for line in lines)
            assert len(run["ranks"]) == ranks and run["layers"]
            assert sum(r["expanded_states"] for r in run["ranks"]) == result["state_count"]
            assert sum(run["communication"]["candidates_" + k] for k in
                       ("same_rank", "same_node", "other_node")) == result["edges"]
            assert 0 <= run["communication_overhead"]["overhead_percent"] <= 100
            assert run["load_imbalance"]["imbalance_ratio"] >= 1
            assert run["memory"]["max_rank_peak_rss_bytes"] > 0
            phases = run["execution_time_breakdown"]
            total = sum(phases[k + "_seconds"] for k in
                        ("state_generation", "encoding", "communication",
                         "duplicate_detection", "synchronization", "other"))
            assert math.isclose(total, sum(r["elapsed_seconds"] for r in run["ranks"])
                                / ranks, abs_tol=1e-8)
    assert records[0] == records[1] == records[2], records
    assert all(s == states[0] for s in states)
    if game == "mancala_basic":
        # Counts verified with an independent sowing loop.
        expected = {(2, 1): (14, 13, 3, 4), (2, 4): (183, 240, 75, 19)}
        fields = ("state_count", "edges", "extra_turn_edges", "terminal_states")
        assert tuple(records[0][key] for key in fields) == expected[m, n]
        if (m, n) == (2, 4):
            # Sowing the second pit ends in the opponent's store. Keep mover first.
            assert "4 0 5 5" in states[0]


with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    env = dict(os.environ, MANCALA_RESULTS_DIR=str(root))
    subprocess.run([BIN / "kalah_bfs", "2", "1"], env=env, check=True)
    assert len(list((root / "default/kalah/2-1").glob("*.json"))) == 1
    for invalid in ("../other", ".", "..", "", "a/b"):
        assert subprocess.run([BIN / "kalah_bfs", "2", "1", "--experiment", invalid],
                              env=env).returncode != 0
    for game, m, n in CASES:
        check(root, game, m, n)
    subprocess.run([sys.executable, ROOT / "src/analysis/collect_results.py",
                    "--results-root", root, "--experiment", "trial"], check=True)
    groups = json.loads((root / "trial/derived/runs.json").read_text())
    assert len(groups) == len(CASES) * len(RANKS)
    for group in groups:
        assert len(group["baseline"]["sources"]) == 1
        ratio = group["baseline"]["median_seconds"] / group["elapsed_seconds"]["median"]
        assert group["speedup"] == ratio
        assert group["parallel_efficiency_percent"] == 100 * ratio / group["ranks"]
