"""Plots for the M1 blog post: the gamepad deadzone rescaling and the FixedStep stall cap.

Regenerate from this directory with `python m1-plots.py .` (needs numpy and matplotlib).
It writes m1-deadzone.png and m1-stall-cap.png into the directory given as the argument.
"""
import sys
import numpy as np
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

SURFACE, TEXT, TEXT2, GRID = "#ffffff", "#191919", "#666666", "#e6e6e6"
BLUE, ORANGE = "#257de0", "#f47230"  # categorical slots 1 and 2, validated as a pair
DZ_FILL = "#f2f2f2"

plt.rcParams.update({
    "figure.facecolor": SURFACE, "axes.facecolor": SURFACE,
    "axes.edgecolor": "#bdbdbd", "axes.labelcolor": TEXT2, "axes.titlecolor": TEXT,
    "xtick.color": TEXT2, "ytick.color": TEXT2, "text.color": TEXT,
    "axes.grid": True, "grid.color": GRID, "grid.linewidth": 0.8,
    "axes.spines.top": False, "axes.spines.right": False,
    "font.size": 12, "axes.titlesize": 15, "axes.titleweight": "bold", "axes.titlelocation": "left",
    "legend.frameon": False,
})


def deadzone(out):
    dz = 7849.0 / 32767.0  # XInput's left-stick deadzone, normalized
    x = np.linspace(0.0, np.sqrt(2.0), 2000)
    old = np.where(x <= dz, 0.0, x * (1.0 - dz) + dz)
    new = np.where(x <= dz, 0.0, (np.minimum(x, 1.0) - dz) / (1.0 - dz))
    # break the old curve at the jump so it isn't drawn as a steep line
    old_plot = old.copy()
    old_plot[np.argmax(x > dz)] = np.nan

    fig, ax = plt.subplots(figsize=(8, 5), dpi=200)
    ax.axvspan(0, dz, color=DZ_FILL, zorder=0)
    ax.text(dz / 2, 1.33, "deadzone", ha="center", va="center", color=TEXT2, fontsize=11)
    ax.axvline(1.0, color="#bdbdbd", lw=1, ls=":", zorder=1)
    ax.text(1.0, 1.36, "full tilt\nalong an axis", color=TEXT2, fontsize=10, ha="center", va="center")

    ax.plot(x, old_plot, color=ORANGE, lw=2, ls="--", label="first formula", zorder=3)
    ax.plot(x, new, color=BLUE, lw=2, label="final formula", zorder=4)

    # the jump at the deadzone edge
    ax.annotate("", xy=(dz, dz * (1 - dz) + dz), xytext=(dz, 0.0),
                arrowprops=dict(arrowstyle="-|>", color=ORANGE, lw=1.2), zorder=5)
    ax.annotate("first formula jumps\nfrom 0 to 0.42 at the edge", xy=(dz + 0.005, 0.16), xytext=(0.52, 0.1),
                color=TEXT, fontsize=11, va="center",
                arrowprops=dict(arrowstyle="-", color=TEXT2, lw=0.8, shrinkA=4, shrinkB=2))

    # direct labels at the right end
    ax.text(np.sqrt(2) + 0.01, old[-1], "first: grows past 1\non a diagonal", color=TEXT, fontsize=11, va="center")
    ax.text(np.sqrt(2) + 0.01, new[-1] - 0.06, "final: clamped to 1", color=TEXT, fontsize=11, va="center")

    ax.set_xlim(0, np.sqrt(2))
    ax.set_ylim(0, 1.42)
    ax.set_xlabel("stick length before the deadzone (√2 is full tilt on a diagonal)")
    ax.set_ylabel("stick length after the deadzone")
    ax.set_title("Radial deadzone: rescaled, not shifted")
    ax.legend(loc="upper left", bbox_to_anchor=(0.18, 1.0))
    fig.tight_layout()
    fig.savefig(out, bbox_inches="tight")


def stall(out):
    step = 1.0 / 120.0
    t = np.geomspace(step, 10.0, 4000)
    uncapped = np.floor(t / step + 1e-9)
    capped = np.minimum(uncapped, 8)

    fig, ax = plt.subplots(figsize=(8, 5), dpi=200)
    ax.plot(t, uncapped, color=ORANGE, lw=2, ls="--", label="without a cap")
    ax.plot(t, capped, color=BLUE, lw=2, label="FixedStep, at most 8")
    ax.set_xscale("log")
    ax.set_yscale("log")

    knee = 8 * step
    ax.axvline(knee, color="#bdbdbd", lw=1, ls=":")
    ax.text(knee * 1.08, 1.1, "the cap takes over\nat 8 steps (67 ms)", color=TEXT2, fontsize=10, va="bottom")
    ax.text(10.6, uncapped[-1], "10 s debugger break:\n1,200 steps", color=TEXT, fontsize=11, va="center")
    ax.text(10.6, 8, "8 steps,\nthe rest dropped", color=TEXT, fontsize=11, va="center")

    ax.set_xlim(step, 10.0)
    ax.set_ylim(0.8, 2000)
    ax.set_xticks([step, 0.1, 1, 10], ["8 ms\n(one step)", "0.1 s", "1 s", "10 s"])
    ax.set_yticks([1, 8, 100, 1200], ["1", "8", "100", "1,200"])
    ax.minorticks_off()
    ax.set_xlabel("length of the stall, at 120 steps per second (log scale)")
    ax.set_ylabel("steps run in the next frame (log scale)")
    ax.set_title("A stall becomes at most 8 catch-up steps")
    ax.legend(loc="upper left")
    fig.tight_layout()
    fig.savefig(out, bbox_inches="tight")


if __name__ == "__main__":
    d = sys.argv[1]
    deadzone(d + "/m1-deadzone.png")
    stall(d + "/m1-stall-cap.png")
