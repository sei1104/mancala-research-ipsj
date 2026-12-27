"""Per-board scaling plots for experiments with multi-node measurements."""
from statistics import median

import matplotlib.pyplot as plt
from plot_axes import save_variants, save_speedup


def plot_multi_node(times, out, title, styles):
    boards = sorted({b for b, nodes, _ in times if nodes > 1})
    for board in boards:
        data = {(n, r): values for (b, n, r), values in times.items() if b == board}
        nodes = sorted({n for n, _ in data})
        ranks = sorted({r for _, r in data})
        shared = [r for r in ranks if sum((n, r) in data for n in nodes) >= 2]
        baseline = median(data[1, 1]) if (1, 1) in data else None
        folder = out / "multi_node" / f"m{board[0]}_n{board[1]}"
        folder.mkdir(parents=True, exist_ok=True)
        for name in ("elapsed", "speedup", "same_ranks"):
            speed = name == "speedup"
            bars = name == "same_ranks"
            if speed and baseline is None:
                print(f"{board}: skipping speedup (no 1-node, 1-rank baseline)")
                continue
            if bars and not shared:
                print(f"{board}: skipping same_ranks (no shared rank counts)")
                continue

            fig, ax = plt.subplots(figsize=(7.4, 4.5), layout="constrained")
            ax.set_title(f"{title}   (m, n) = {board}", pad=12)
            ax.set_ylabel("Speedup vs. 1 node, 1 rank" if speed else "Elapsed time (s)")
            ax.grid(axis="y", alpha=.25)
            ax.set_axisbelow(True)
            ax.spines[["top", "right"]].set_visible(False)
            if bars:
                ax.set_xticks(range(len(shared)), labels=shared)
                ax.set_xlim(-.6, len(shared) - .4)
                ax.set_xlabel("Total MPI ranks")
            else:
                ax.set_xscale("log", base=2)
                ticks = ranks if len(ranks) <= 10 else [
                    r for r in ranks if r & (r - 1) == 0 or r == ranks[-1]]
                ax.set_xticks(ticks, labels=ticks)
                ax.set_xlabel("Total MPI ranks · log₂ scale")
                if speed:
                    ideal = [min(ranks) * (max(ranks) / min(ranks)) ** (i / 100)
                             for i in range(101)]
                    ax.plot(ideal, ideal, "--", color=".55", label="Ideal")
                else:
                    ax.set_yscale("log")
                    ax.set_ylabel("Elapsed time (s) · log scale")

            for i, n in enumerate(nodes):
                counts = [r for r in (shared if bars else ranks) if (n, r) in data]
                if not counts:
                    continue
                color, marker = styles[i % len(styles)]
                label = f"{n} node" + ("s" if n > 1 else "")
                width = .76 / len(nodes)
                x = ([shared.index(r) + (i - (len(nodes) - 1) / 2) * width
                      for r in counts] if bars else counts)
                y, low, high = [], [], []
                for pos, r in zip(x, counts):
                    samples = data[n, r]
                    value = baseline / median(samples) if speed else median(samples)
                    points = [baseline / t for t in samples] if speed else samples
                    y.append(value)
                    low.append(value - min(points))
                    high.append(max(points) - value)
                    if len(samples) > 1:
                        ax.scatter([pos] * len(points), points, color=color, s=18, zorder=4)
                if bars:
                    ax.bar(x, y, width, label=label, color=color, alpha=.8,
                           yerr=[low, high], capsize=4)
                else:
                    ax.errorbar(x, y, yerr=[low, high], color=color, marker=marker,
                                label=label, capsize=4, linewidth=1.6)
            ax.legend(frameon=False)
            if speed:
                ax.set_title(f"{title} · Speedup   (m, n) = {board}", weight="bold", pad=12)
                save_speedup(ax, folder, 220)
            else:
                save_variants(fig, folder / f"{name}", 220)
            plt.close(fig)
        print(f"Wrote multi-node plots to {folder}")
