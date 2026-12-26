"""Axis formatting shared by MPI performance figures."""


def rank_axis(ax, ranks):
    ticks = sorted(set(ranks))
    # Give each doubling the same width without compressing dense linear sweeps.
    doubling = len(ticks) >= 3 and all(b >= 2 * a for a, b in zip(ticks, ticks[1:]))
    if doubling:
        ax.set_xscale("log", base=2)
        ax.set_xticks([], minor=True)
        ax.set_xlabel(f"{ax.get_xlabel()} · log₂ scale")
    if doubling or len(ticks) <= 16:
        ax.set_xticks(ticks, labels=[str(r) for r in ticks])
    ax.tick_params(axis="x", labelsize=11, pad=5)
