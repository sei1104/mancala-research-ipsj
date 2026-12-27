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


def save_variants(fig, path, dpi, *, axes=None, formats=("png", "svg"), base=10):
    """Save the original and a log-y variant, leaving signed panels alone."""
    import math
    from shutil import copyfile

    for ext in formats:
        fig.savefig(path.parent / f"{path.name}.{ext}", dpi=dpi)
    changed = False
    for ax in axes if axes is not None else fig.axes:
        if ax.get_yscale() == "log":
            continue
        changed = True
        if not math.isfinite(ax.dataLim.minposy):
            ax.text(.5, .5, "No positive values", transform=ax.transAxes,
                    ha="center", va="center")
            ax.set_yticks([])
            continue
        ax.set_yscale("log", base=base, nonpositive="clip")
        ax.autoscale(axis="y")
        label = "log₂ scale" if base == 2 else "log₁₀ scale"
        ax.set_ylabel(" · ".join(filter(None, [ax.get_ylabel(), label])))
    for ext in formats:
        target = path.parent / f"{path.name}_log.{ext}"
        if changed:
            fig.savefig(target, dpi=dpi)
        else:
            copyfile(path.parent / f"{path.name}.{ext}", target)


def save_speedup(ax, folder, dpi):
    save_variants(ax.figure, folder / "speedup", dpi, axes=[ax], base=2)


def save_png_svg(fig, path, dpi):
    """Write a PNG and its vector counterpart from the same figure."""
    fig.savefig(path, dpi=dpi)
    fig.savefig(path.with_suffix(".svg"), dpi=dpi)
