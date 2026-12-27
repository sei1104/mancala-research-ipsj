"""Exercise Kalah plots with synthetic records in an isolated directory."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile

SCRIPT = Path(__file__).resolve().parents[1] / "src/analysis/plot_results.py"


def test_kalah_plots():
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        folder = root / "trial/kalah/2-1"
        folder.mkdir(parents=True)
        out = root / "trial/figures/kalah"

        def record(nodes, ranks, metrics=True, host="a"):
            data = dict(status="completed", program="kalah_ygm", provenance={"git_commit": "test"},
                        board=dict(rule="kalah", pits=2, stones=1),
                        environment=dict(node_count=nodes, rank_count=ranks,
                                         node_hostnames=[host, "b"][:nodes]),
                        output=dict(metrics=metrics, dump_states=False),
                        result=dict(state_count=8, elapsed_seconds=1 / ranks),
                        memory=dict(max_rank_peak_rss_bytes=50000000))
            (folder / f"{nodes}-{ranks}-{metrics}.json").write_text(json.dumps(data))

        def plot(*flags):
            subprocess.run([sys.executable, "-B", SCRIPT, "--results-root", root,
                            "--experiment", "trial", "--game", "kalah", *flags], check=True)

        record(1, 2)
        other = root / "other/kalah/2-1"
        other.mkdir(parents=True)
        (other / "ignored.json").write_text("{}")
        plot()
        assert {p.stem for p in out.glob("*.png")} == {"states"}
        assert (out / "states.svg").is_file()
        assert not (out / "states.pdf").exists()
        assert not list(out.glob("states_log.*"))
        assert not (out / "multi_node").exists()
        record(1, 1, host="c")
        plot("--hostname", "a")
        assert not (out / "speedup.png").exists()
        record(2, 4)
        plot("--metrics", "true", "--board", "2", "1")
        multi = out / "multi_node/m2_n1"
        assert {p.stem for p in multi.glob("*.png")} == {"elapsed", "elapsed_log", "speedup", "speedup_log"}
        record(2, 2)
        record(1, 4, False)
        plot("--metrics", "true")
        plot("--by-board", "--metrics", "true")
        for name in ("speedup", "speedup_log", "nodes", "nodes_log", "by_board/m2_n1", "by_board/m2_n1_log"):
            for ext in ("png", "svg"):
                assert (out / f"{name}.{ext}").stat().st_size > 0
        for ext in ("png", "svg"):
            assert (multi / f"same_ranks_log.{ext}").stat().st_size > 0
            assert (multi / f"same_ranks.{ext}").stat().st_size > 0
        assert not list(out.rglob("*.pdf"))
        assert not list(out.glob("memory*"))
        assert not (root / "trial/figures/states.png").exists()


if __name__ == "__main__":
    test_kalah_plots()
