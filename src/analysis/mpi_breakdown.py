"""Compare application timings with the relative MAP call-time distribution."""
from collections import defaultdict
import json
from pathlib import Path
import re
from statistics import median

import matplotlib.pyplot as plt
from plot_axes import save_png_svg

FUNCTIONS = ("Isend", "Allreduce", "Barrier", "Irecv", "Issend", "Reduce")
GREENS = ["#075537", "#29925c", "#6ac68e", "#afe5be"]
BLUES = ["#082f68", "#14549a", "#287ac0", "#53a0df", "#86c2f3", "#b7ddfa"]


def draw_row(ax, y, label, parts, seconds, total, longest, colors):
    ax.text(0, y + 12, label, color=colors[1], weight="bold", fontsize=16, va="center")
    ax.text(0, y - 13, f"{seconds/total:.1%} · {seconds:.3f} s", fontsize=10, va="center")
    scale = sum(parts.values())
    left = 135
    last = 0
    for i, (name, value) in enumerate(sorted(parts.items(), key=lambda x: -x[1])):
        share = value / scale if scale else 0
        width = 575 * seconds / longest * share
        center = left + width / 2
        color = colors[i]
        ink = "white" if i < len(colors) // 2 else "#102434"
        if width:
            ax.barh(y, width, left=left, height=51, color=color,
                    edgecolor="white", linewidth=.5)
            if width >= 18:
                ax.text(center, y, str(i+1), color=ink, weight="bold",
                        ha="center", va="center", fontsize=12)
            else:
                last = max(center, last + 20)
                ax.annotate(str(i+1), (center, y+24), (last, y+41),
                            ha="center", va="center", fontsize=9,
                            arrowprops=dict(arrowstyle="-", color="#536474", lw=.8))
        left += width
        x, row = 775, y + ((len(parts) - 1) / 2 - i) * 30
        ax.scatter(x, row, s=235, color=color)
        ax.text(x, row, str(i+1), ha="center", va="center", fontsize=10, color=ink)
        ax.text(x+20, row, name, va="center", fontsize=11)
        ax.text(x+210, row, "<0.1%" if 0 < share < .0005 else f"{share:.1%}",
                ha="right", va="center", fontsize=11, weight="bold")


def summarize(runs):
    parts = {k: median(t[k+"_seconds"] for t in runs) for k in
             ("state_generation", "encoding", "duplicate_detection", "initialization", "other")}
    compute = {"局面生成": parts["state_generation"], "符号化": parts["encoding"],
               "重複判定": parts["duplicate_detection"],
               "初期化ほか": parts["initialization"] + parts["other"]}
    mpi = median(t["communication_seconds"] + t["synchronization_seconds"] for t in runs)
    return compute, mpi


def save_shares(timings, path, title):
    ranks, shares, labels = [], [], []
    for rank, records in sorted(timings.items()):
        compute, mpi = summarize([d["execution_time_breakdown"] for d in records])
        seconds = sum(compute.values())
        if seconds + mpi <= 0:
            continue
        ranks.append(rank)
        shares.append(100 * seconds / (seconds + mpi))
        labels.append(f"{rank}\n(n={len(records)})")
    if not ranks:
        return
    with plt.rc_context({"font.family": ["Noto Sans CJK JP", "DejaVu Sans"]}):
        fig, ax = plt.subplots(figsize=(max(7, len(ranks)*1.05), 4.6), layout="constrained")
        x = range(len(ranks))
        for name, values, bottom, color in [
            ("Compute", shares, 0, "#218358"),
            ("MPI", [100-v for v in shares], shares, "#206bc0"),
        ]:
            bars = ax.bar(x, values, bottom=bottom, width=.68, color=color, label=name)
            ax.bar_label(bars, labels=[f"{v:.1f}%" if v >= 6 else "" for v in values],
                         label_type="center", color="white", weight="bold")
        ax.set_xticks(x, labels)
        ax.set_yticks(range(0, 101, 20), [f"{v}%" for v in range(0, 101, 20)])
        ax.set(ylim=(0, 100), xlabel="MPI ranks", ylabel="時間の割合")
        ax.set_title(title, loc="left", pad=14)
        ax.legend(loc="lower right", bbox_to_anchor=(1, 1), ncol=2, frameon=False)
        ax.spines[["top", "right"]].set_visible(False)
        save_png_svg(fig, path, dpi=170)
        plt.close(fig)


def save_breakdowns(folder, rows, out, prefix):
    game, board = folder.parent.name, folder.name
    timings = defaultdict(list)
    for path in folder.glob("*.json"):
        d = json.loads(path.read_text(encoding="utf-8"))
        b = d.get("board", {})
        if (d.get("status") != "completed" or b.get("game") != game
                or f"{b.get('pits')}-{b.get('stones')}" != board
                or not d["output"]["metrics"] or d["output"]["dump_states"]
                or not d.get("execution_time_breakdown")):
            continue
        env = d["environment"]
        if env["node_count"] == rows[0]["nodes"]:
            timings[env["rank_count"]].append(d)

    game_name = {"mancala_basic": "マンカラ・ベーシック", "kalah": "カラハ"}.get(game, game)
    title = f"{game_name}（{board.replace('-', ',')}）"
    save_shares(timings, out / f"{prefix}breakdown_percent.png",
                f"{title} · {rows[0]['nodes']}ノード")
    detail_dir = out / f"{board}-breakdown"
    detail_dir.mkdir(exist_ok=True)
    for rank in sorted({r["ranks"] for r in rows}):
        records = [r for r in rows if r["ranks"] == rank]
        files = {Path(r["file"]).name for r in records}
        jobs = {m[1] for f in files if (m := re.search(r"_(\d+\.opbs)_\d+\.map$", f))}
        runs = [d["execution_time_breakdown"] for d in timings[rank]
                if not jobs or d.get("launch", {}).get("job_id") in jobs]
        calls = {name: [r["ms_per_rank"] for r in records if r["function"] == "MPI_"+name]
                 for name in FUNCTIONS}
        if len(runs) != len(files) or any(len(v) != len(files) for v in calls.values()):
            print(f"Skipping {prefix}{rank}p: incomplete JSON/MAP measurements")
            continue
        compute, m = summarize(runs)
        functions = {k: median(v) for k, v in calls.items()}
        c = sum(compute.values())
        if not sum(functions.values()) or not c+m:
            print(f"Skipping {prefix}{rank}p: no timing data")
            continue
        with plt.rc_context({"font.family": ["Noto Sans CJK JP", "DejaVu Sans"]}):
            fig = plt.figure(figsize=(11.5, 4.7))
            ax = fig.add_axes([.03, 0, .94, 1], xlim=(0, 1000), ylim=(0, 440))
            ax.axis("off")
            ax.text(0, 412, f"{title}　{rank}ランク · {len(runs)}回測定",
                    fontsize=12, weight="bold")
            draw_row(ax, 325, "Compute", compute, c, c+m, max(c, m), GREENS)
            draw_row(ax, 140, "MPI", functions, m, c+m, max(c, m), BLUES)
            save_png_svg(fig, detail_dir / f"{prefix}breakdown_{rank}p.png", dpi=170)
            plt.close(fig)
