"""The M3 blog diagrams.

- m3-rail.png: the rail from game/vespera/main.cpp seen from above, rebuilt with rail.cpp's centripetal Catmull-Rom
- m3-rigid-play-field.png: top-down view of the play field on the rail's tightest turn, rigid (one frame at the ship) against a frame per z
- m3-interpolation.png: when the ship, the frame and the bullets are drawn between two simulation steps (alpha and alpha - 1)
- m3-ring-fix.png: where one second of rings crosses the ship's plane, before and after varying the cone per ring
  (computed with the formula in game/vespera/sandbox.cpp, fire_rings)
- m3-frame.drawio / m3-frame.png: one frame's data flow, from input through the sandbox and the render packet to the GPU

Regenerate from this directory with:
    uv run --with matplotlib --with numpy --with pillow python m3-diagrams.py .
The .drawio file is written by this script; export it to PNG with draw.io desktop:
    draw.io -x -f png -s 2 -b 16 -o m3-frame.png m3-frame.drawio
The draw.io helpers and palette come from m2-diagrams.py; the plot style matches m1-plots.py.
"""
import importlib.util
import math
import os
import re
import sys

sys.dont_write_bytecode = True  # loading m2-diagrams.py below would otherwise leave a __pycache__ here

import numpy as np
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.collections import LineCollection
from matplotlib.colors import LinearSegmentedColormap
from matplotlib.path import Path
from matplotlib.patches import Circle, PathPatch, Polygon, Rectangle

_spec = importlib.util.spec_from_file_location("m2", os.path.join(os.path.dirname(os.path.abspath(__file__)), "m2-diagrams.py"))
m2 = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(m2)

SURFACE, TEXT, TEXT2, GRID = "#ffffff", "#191919", "#666666", "#e6e6e6"
BLUE, ORANGE = "#257de0", "#f47230"  # categorical slots 1 and 2, as in m1-plots.py
BAND = "#eef1f5"
RAIL = "#8a94a6"

plt.rcParams.update({
    "figure.facecolor": SURFACE, "axes.facecolor": SURFACE,
    "axes.edgecolor": "#bdbdbd", "axes.labelcolor": TEXT2, "axes.titlecolor": TEXT,
    "xtick.color": TEXT2, "ytick.color": TEXT2, "text.color": TEXT,
    "axes.grid": True, "grid.color": GRID, "grid.linewidth": 0.8,
    "axes.spines.top": False, "axes.spines.right": False,
    "font.size": 12, "axes.titlesize": 14, "axes.titleweight": "bold", "axes.titlelocation": "left",
    "legend.frameon": False,
})

# the sandbox's defaults (game/vespera/sandbox.h, sandbox.cpp)
HALF_WIDTH, HALF_HEIGHT = 12.0, 7.0
ENEMY_Z, BEHIND, BEYOND = 60.0, 5.0, 20.0
CORRIDOR = 30.0
SPREAD, BULLETS_PER_RING, RINGS_PER_SEC, RING_TURN = 0.2, 256, 15, 7.5
RING_SCALE_STEP = 0.618034
HIT_RADIUS = 0.35


# ---------------------------------------------------------------- the rail, rebuilt from main.cpp

HERE = os.path.dirname(os.path.abspath(__file__))
MAIN_CPP = os.path.join(HERE, "..", "..", "..", "game", "vespera", "main.cpp")
SAMPLES_PER_SEGMENT = 64        # Rail::create's default
LANDSCAPE_MARGIN = 400.0        # main.cpp, k_landscape_margin
MAX_SLOPE = 0.95                # rail.cpp, k_max_slope


def load_rail_points():
    """k_rail_points from main.cpp, so the figure follows the game."""
    src = open(MAIN_CPP, encoding="utf-8").read()
    block = re.search(r"k_rail_points\[\]\s*=\s*\{(.*?)\};", src, re.S).group(1)
    num = r"\s*(-?[\d.]+)f?\s*"
    return np.array([[float(v) for v in m] for m in re.findall(rf"tg::pos3f\({num},{num},{num}\)", block)])


def catmull_rom(p0, p1, p2, p3, u):
    """Centripetal Catmull-Rom in the Barry-Goldman style, as rail.cpp's catmull_rom."""
    knot = lambda a, b: math.sqrt(np.linalg.norm(b - a))
    t0 = 0.0
    t1 = t0 + knot(p0, p1)
    t2 = t1 + knot(p1, p2)
    t3 = t2 + knot(p2, p3)
    t = t1 + (t2 - t1) * u
    blend = lambda a, b, ta, tb: a + (b - a) * ((t - ta) / (tb - ta))
    a1, a2, a3 = blend(p0, p1, t0, t1), blend(p1, p2, t1, t2), blend(p2, p3, t2, t3)
    return blend(blend(a1, a2, t0, t2), blend(a2, a3, t1, t3), t1, t2)


def rail_samples(points):
    """Positions at param k / SAMPLES_PER_SEGMENT, as Rail::create's arc-length table (closed: no repeat of the first)."""
    n = len(points)
    return np.array([catmull_rom(points[(s - 1) % n], points[s], points[(s + 1) % n], points[(s + 2) % n], i / SAMPLES_PER_SEGMENT)
                     for s in range(n) for i in range(SAMPLES_PER_SEGMENT)])


def rail_stats(samples):
    closed = np.vstack([samples, samples[:1]])
    steps = np.diff(closed, axis=0)
    length = float(np.sum(np.linalg.norm(steps, axis=1)))
    slope = float(np.max(np.abs(steps[:, 1]) / np.linalg.norm(steps, axis=1)))
    # horizontal turn radius from the circle through neighbouring samples (about 4.4 m apart);
    # at 512 samples per segment the minimum converges to the same 94 m, wider spacings average it with the straights
    xz = samples[:, [0, 2]]
    k = 1
    radii = []
    for i in range(len(xz)):
        a, b, c = xz[i - k], xz[i], xz[(i + k) % len(xz)]
        cross = abs((b - a)[0] * (c - a)[1] - (b - a)[1] * (c - a)[0])
        radii.append(np.linalg.norm(b - a) * np.linalg.norm(c - b) * np.linalg.norm(a - c) / (2 * cross) if cross > 1e-9 else 1e9)
    radii = np.array(radii)
    return length, slope, radii


RAIL_POINTS = load_rail_points()
RAIL_SAMPLES = rail_samples(RAIL_POINTS)
RAIL_LENGTH, RAIL_SLOPE, RAIL_RADII = rail_stats(RAIL_SAMPLES)


def rail_figure(out):
    fig, ax = plt.subplots(figsize=(11, 9.4), dpi=150)
    xz = RAIL_SAMPLES[:, [0, 2]]
    height = RAIL_SAMPLES[:, 1]

    # the corridor: a band 30 m either side, horizontally
    forward = np.roll(xz, -1, axis=0) - np.roll(xz, 1, axis=0)
    forward /= np.linalg.norm(forward, axis=1)[:, None]
    right = np.column_stack([forward[:, 1], -forward[:, 0]])
    outer, inner = xz + right * CORRIDOR, xz - right * CORRIDOR
    verts = np.vstack([outer, outer[:1], inner[::-1], inner[-1:]])
    codes = [Path.MOVETO] + [Path.LINETO] * (len(outer) - 1) + [Path.CLOSEPOLY] + [Path.MOVETO] + [Path.LINETO] * (len(inner) - 1) + [Path.CLOSEPOLY]
    ax.add_patch(PathPatch(Path(verts, codes), facecolor=BAND, edgecolor="none", zorder=0))

    # the landscape's extent
    lo = RAIL_POINTS[:, [0, 2]].min(axis=0) - LANDSCAPE_MARGIN
    hi = RAIL_POINTS[:, [0, 2]].max(axis=0) + LANDSCAPE_MARGIN
    ax.add_patch(Rectangle(lo, *(hi - lo), fill=False, edgecolor="#bdbdbd", lw=1.2, ls=(0, (6, 4))))
    ax.text(lo[0] + 15, hi[1] - 15, "landscape: the rail's extent + 400 m (42,876 line segments)", fontsize=10.5, color=TEXT2, va="top")

    # the rail, coloured by height (one hue, light to dark)
    heights = LinearSegmentedColormap.from_list("height", ["#a9cdf5", "#0b3d91"])
    closed = np.vstack([xz, xz[:1]])
    segments = np.stack([closed[:-1], closed[1:]], axis=1)
    lines = LineCollection(segments, cmap=heights, linewidths=3.2, capstyle="round", zorder=2)
    lines.set_array(height)
    ax.add_collection(lines)
    bar = fig.colorbar(lines, ax=ax, shrink=0.6, pad=0.02)
    bar.set_label("rail height (m)")
    bar.outline.set_visible(False)

    # control points, numbered in main.cpp's order
    centre = RAIL_POINTS[:, [0, 2]].mean(axis=0)
    for i, p in enumerate(RAIL_POINTS):
        x, z = p[0], p[2]
        ax.plot(x, z, "o", ms=8, mfc=SURFACE, mec=TEXT, mew=1.2, zorder=3)
        away = np.array([x, z]) - centre
        away = away / np.linalg.norm(away) * 48
        ax.text(x + away[0], z + away[1], str(i), ha="center", va="center", fontsize=10, color=TEXT2)

    # where distance 0 is, and the direction of travel
    ax.annotate("", xy=xz[20], xytext=xz[0], arrowprops=dict(arrowstyle="-|>", color="#2e9e4f", lw=2, mutation_scale=18), zorder=4)
    ax.text(xz[0][0] - 10, xz[0][1] - 75, "distance 0,\ndirection of travel", ha="center", va="top", fontsize=10.5, color=TEXT)

    # the tightest turn
    i = int(np.argmin(RAIL_RADII))
    ax.annotate(f"tightest turn:\nradius about {RAIL_RADII[i]:.0f} m", xy=xz[i], xytext=(xz[i][0] - 330, xz[i][1] + 230),
                fontsize=10.5, color=TEXT, arrowprops=dict(arrowstyle="-|>", color=TEXT2, lw=1))
    ax.annotate("corridor:\n30 m either side", xy=(-505, -150), xytext=(-420, -170), fontsize=10, color=TEXT2,
                arrowprops=dict(arrowstyle="-", color=TEXT2, lw=0.8))

    ax.set_aspect("equal")
    ax.set_xlim(lo[0] - 40, hi[0] + 40)
    ax.set_ylim(lo[1] - 40, hi[1] + 40)
    ax.set_xlabel("x (m)")
    ax.set_ylabel("z (m)")
    ax.set_title("The M3 rail from above")
    ax.text(0.0, -0.09,
            f"{len(RAIL_POINTS)} control points (game/vespera/main.cpp), a closed {RAIL_LENGTH:,.0f} m loop, {height.min():.0f} to {height.max():.0f} m high.\n"
            f"Steepest: |forward.y| = {RAIL_SLOPE:.2f}, against the {MAX_SLOPE} limit that keeps the horizon level.",
            transform=ax.transAxes, fontsize=10.5, color=TEXT2, va="top")
    fig.tight_layout(rect=(0, 0.03, 1, 1))
    fig.savefig(out, facecolor=SURFACE)
    plt.close(fig)


# ---------------------------------------------------------------- the rigid play field, top down

TURN_RADIUS = float(round(RAIL_RADII.min()))  # the rail's tightest turn


def corner_outside():
    """How far the rigid box's far corner sits outside the corridor on a turn of TURN_RADIUS."""
    z_ahead = ENEMY_Z + BEYOND
    theta = math.asin(z_ahead / (TURN_RADIUS + CORRIDOR))
    edge_x = TURN_RADIUS - (TURN_RADIUS + CORRIDOR) * math.cos(theta)  # the corridor's inner-side edge at that z
    return edge_x + HALF_WIDTH


def rail_point(s, lateral=0.0):
    """Top-down (x, z) of a rail turning right with TURN_RADIUS, s metres from the ship, offset sideways."""
    theta = s / TURN_RADIUS
    px, pz = TURN_RADIUS * (1.0 - np.cos(theta)), TURN_RADIUS * np.sin(theta)
    rx, rz = np.cos(theta), -np.sin(theta)  # the frame's right
    return px + lateral * rx, pz + lateral * rz


def draw_corridor(ax):
    s = np.linspace(-25, 115, 300)
    lx, lz = rail_point(s, -CORRIDOR)
    rx, rz = rail_point(s, CORRIDOR)
    ax.add_patch(Polygon(np.column_stack([np.concatenate([lx, rx[::-1]]), np.concatenate([lz, rz[::-1]])]),
                         closed=True, facecolor=BAND, edgecolor="none", zorder=0))
    cx, cz = rail_point(s)
    ax.plot(cx, cz, color=RAIL, lw=1.2, ls=(0, (6, 4)), zorder=1)
    ax.text(*rail_point(108, 4), "rail", color=TEXT2, fontsize=11, ha="left", va="center")
    ax.text(*rail_point(100, CORRIDOR + 3), "corridor\n(30 m either side)", color=TEXT2, fontsize=10, ha="left", va="center")


def rigid_play_field(out):
    fig, axes = plt.subplots(1, 2, figsize=(12, 6.6), dpi=150)
    ring_targets = np.linspace(-HALF_WIDTH * 0.9, HALF_WIDTH * 0.9, 5)
    z_ahead = ENEMY_Z + BEYOND

    # rigid: one frame at the ship, straight box along the ship's forward
    ax = axes[0]
    draw_corridor(ax)
    ax.add_patch(Rectangle((-HALF_WIDTH, -BEHIND), 2 * HALF_WIDTH, z_ahead + BEHIND,
                           facecolor=BLUE, alpha=0.12, edgecolor=BLUE, lw=1.8, zorder=2))
    for x in ring_targets:
        ax.plot([0, x], [ENEMY_Z, 0], color=BLUE, lw=1.2, zorder=3)
    ax.plot(0, ENEMY_Z, marker="D", color=ORANGE, ms=9, zorder=4)
    ax.plot(0, 0, marker="^", color="#2e9e4f", ms=11, zorder=4)
    ax.annotate(f"the far corner leaves the\ncorridor by {corner_outside():.0f} m:\nterrain can cut through,\nso bullets ignore depth",
                xy=(-11.5, 79), xytext=(-64, 92), fontsize=10, color=TEXT,
                arrowprops=dict(arrowstyle="-|>", color=TEXT2, lw=1))
    ax.set_title("Rigid (M3): one frame, at the ship")
    ax.text(0.0, -0.15, "Bullets fly straight from the enemy to the ship's plane:\nthe pattern on screen is the pattern the simulation made.",
            transform=ax.transAxes, fontsize=10.5, color=TEXT2, va="top")

    # a frame per z: the box and the bullet paths bend with the rail
    ax = axes[1]
    draw_corridor(ax)
    s = np.linspace(-BEHIND, z_ahead, 200)
    lx, lz = rail_point(s, -HALF_WIDTH)
    rx, rz = rail_point(s, HALF_WIDTH)
    ax.add_patch(Polygon(np.column_stack([np.concatenate([lx, rx[::-1]]), np.concatenate([lz, rz[::-1]])]),
                         closed=True, facecolor=ORANGE, alpha=0.10, edgecolor=ORANGE, lw=1.8, zorder=2))
    u = np.linspace(0.0, 1.0, 60)
    for x in ring_targets:
        px, pz = rail_point(ENEMY_Z * (1.0 - u), x * u)  # straight in local coordinates, bent in the world
        ax.plot(px, pz, color=ORANGE, lw=1.2, zorder=3)
    ax.plot(*rail_point(ENEMY_Z), marker="D", color=ORANGE, ms=9, zorder=4)
    ax.plot(0, 0, marker="^", color="#2e9e4f", ms=11, zorder=4)
    ax.set_title("A frame per z (not used)")
    ax.text(0.0, -0.15, "Each object placed with the frame at its own distance:\nthe ring is sheared by the curve between the enemy and the ship.",
            transform=ax.transAxes, fontsize=10.5, color=TEXT2, va="top")

    for ax in axes:
        ax.set_aspect("equal")
        ax.set_xlim(-70, 70)
        ax.set_ylim(-15, 112)
        ax.set_xlabel("x (m), right")
        ax.set_ylabel("z (m), ahead")
    fig.suptitle(f"The play field on the rail's tightest turn (seen from above, radius {TURN_RADIUS:.0f} m)", x=0.01, ha="left", fontsize=16, fontweight="bold")
    fig.tight_layout(rect=(0, 0.04, 1, 0.98))
    fig.savefig(out, facecolor=SURFACE)
    plt.close(fig)


# ---------------------------------------------------------------- interpolation: alpha and alpha - 1

def interpolation(out):
    alpha = 0.4
    fig, ax = plt.subplots(figsize=(11, 4.6), dpi=150)
    ax.grid(False)
    ax.spines["left"].set_visible(False)

    draw_t = alpha  # time in steps, previous step at 0, current step at 1
    rows = [
        (2.0, "ship and rail frame"),
        (1.0, "bullet at p + v·α·step"),
        (0.0, "bullet at p + v·(α − 1)·step"),
    ]
    for y, label in rows:
        ax.plot([-0.25, 2.1], [y, y], color=GRID, lw=1, zorder=0)
        ax.text(-0.3, y, label, ha="right", va="center", fontsize=12)

    # the ship: stored at both steps, drawn between them
    ax.plot([0, 1], [2, 2], color=RAIL, lw=1.5)
    ax.plot([0, 1], [2, 2], "o", color=RAIL, ms=8, mfc="white")
    ax.plot(draw_t, 2, "o", color="#2e9e4f", ms=11)
    ax.text(draw_t, 2.28, "lerp(previous, current, α)", ha="center", fontsize=10.5, color=TEXT2,
            bbox=dict(facecolor=SURFACE, edgecolor="none", pad=1))

    # alpha: extrapolated forward from the current step
    ax.plot(1, 1, "o", color=RAIL, ms=8, mfc="white")
    ax.annotate("", xy=(1 + alpha, 1), xytext=(1, 1), arrowprops=dict(arrowstyle="-|>", color=ORANGE, lw=1.5))
    ax.plot(1 + alpha, 1, "o", color=ORANGE, ms=11)
    ax.text(1 + alpha, 1.28, "one step ahead of the ship:\nup to 18 cm at 22 m/s, 120 Hz", ha="center", fontsize=10.5, color=ORANGE)

    # alpha - 1: back from the current step to the ship's moment
    ax.plot(1, 0, "o", color=RAIL, ms=8, mfc="white")
    ax.annotate("", xy=(draw_t, 0), xytext=(1, 0), arrowprops=dict(arrowstyle="-|>", color=BLUE, lw=1.5))
    ax.plot(draw_t, 0, "o", color=BLUE, ms=11)
    ax.text(draw_t, -0.42, "the same moment as the ship", ha="center", fontsize=10.5, color=BLUE)

    ax.axvline(draw_t, color="#2e9e4f", lw=1.2, ls=(0, (5, 4)), zorder=0)
    ax.set_xticks([0, draw_t, 1, 2])
    ax.set_xticklabels(["previous step", "drawn\n(α = 0.4)", "current step", "next step"])
    ax.set_yticks([])
    ax.set_xlim(-1.75, 2.15)
    ax.set_ylim(-0.75, 2.7)
    ax.set_title("What a frame shows between two simulation steps")
    ax.text(-1.75, -1.45, "Open circles: stored state. The bullet pool keeps only the current position and velocity;\n"
            "bullets move in straight lines, so (α − 1)·step goes back along the velocity to the ship's moment.",
            fontsize=10.5, color=TEXT2, va="top")
    fig.tight_layout(rect=(0, 0.12, 1, 1))
    fig.savefig(out, facecolor=SURFACE)
    plt.close(fig)


# ---------------------------------------------------------------- the ring fix: crossings of the ship's plane

RING_SECONDS = 8
ENEMY_WEAVE, WEAVE_RATE_X, WEAVE_RATE_Y = 0.5, 0.7, 0.45


def ring_crossings(vary_scale):
    """x/y where RING_SECONDS of rings cross z = 0, the enemy weaving as in Sandbox::step and firing as in fire_rings."""
    xs, ys = [], []
    ring_angle, ring_scale = 0.0, 1.0
    for ring in range(RINGS_PER_SEC * RING_SECONDS):
        t = ring / RINGS_PER_SEC
        ex = ENEMY_WEAVE * HALF_WIDTH * math.sin(WEAVE_RATE_X * t)
        ey = ENEMY_WEAVE * HALF_HEIGHT * math.sin(WEAVE_RATE_Y * t)
        spread = SPREAD * math.sqrt(ring_scale) if vary_scale else SPREAD
        for i in range(BULLETS_PER_RING):
            a = math.radians(ring_angle + 360.0 * i / BULLETS_PER_RING)
            # direction (cos·spread, sin·spread, −1): ENEMY_Z metres down in z is ENEMY_Z·spread sideways
            xs.append(ex + math.cos(a) * spread * ENEMY_Z)
            ys.append(ey + math.sin(a) * spread * ENEMY_Z)
        ring_angle = math.fmod(ring_angle + RING_TURN, 360.0)
        ring_scale = math.fmod(ring_scale + RING_SCALE_STEP, 1.0)
    return np.array(xs), np.array(ys)


def ring_fix(out):
    fig, axes = plt.subplots(1, 2, figsize=(12, 5.0), dpi=150)
    panels = [
        (False, ORANGE, "Before: the same cone for every ring", "The center is never crossed: a ship parked there took 0 hits in 60 s."),
        (True, BLUE, "After: cone width varied per ring", "Same probe: 172 hits. Spread × √scale, scale += 0.618 (mod 1)."),
    ]
    for ax, (vary, color, title, caption) in zip(axes, panels):
        xs, ys = ring_crossings(vary)
        ax.add_patch(Rectangle((-2 * HALF_WIDTH, -2 * HALF_HEIGHT), 4 * HALF_WIDTH, 4 * HALF_HEIGHT,
                               fill=False, edgecolor="#bdbdbd", lw=1, ls=(0, (5, 4))))
        ax.add_patch(Rectangle((-HALF_WIDTH, -HALF_HEIGHT), 2 * HALF_WIDTH, 2 * HALF_HEIGHT,
                               fill=False, edgecolor=TEXT2, lw=1.5))
        ax.scatter(xs, ys, s=0.4, color=color, alpha=0.5, linewidths=0)
        ax.plot(0, 0, marker="^", color="#2e9e4f", ms=9, zorder=4)
        ax.add_patch(Circle((0, 0), HIT_RADIUS, fill=False, edgecolor="#2e9e4f", lw=1, zorder=4))
        ax.set_title(title)
        ax.text(0.0, -0.2, caption, transform=ax.transAxes, fontsize=10.5, color=TEXT2, va="top")
        ax.set_aspect("equal")
        ax.set_xlim(-26, 26)
        ax.set_ylim(-16, 16)
        ax.set_xlabel("x (m)")
        ax.set_ylabel("y (m)")
    axes[0].text(-HALF_WIDTH + 0.5, HALF_HEIGHT - 0.5, "play field", fontsize=9.5, color=TEXT2, va="top")
    axes[0].text(-2 * HALF_WIDTH + 0.5, 2 * HALF_HEIGHT - 0.5, "bullet bounds", fontsize=9.5, color=TEXT2, va="top")
    fig.suptitle(f"Where {RING_SECONDS} s of rings cross the ship's plane ({RINGS_PER_SEC} rings/s × {BULLETS_PER_RING}, enemy weaving)",
                 x=0.01, ha="left", fontsize=15, fontweight="bold")
    fig.tight_layout(rect=(0, 0.05, 1, 0.97))
    fig.savefig(out, facecolor=SURFACE)
    plt.close(fig)


# ---------------------------------------------------------------- one frame in M3 (draw.io)

def build_m3_frame(drawio_path):
    d = m2.Doc()
    mono = "<font face='Courier New'>{}</font>".format
    d.vertex("Vespera: one frame in M3, from input to the GPU", m2.TITLE, 30, 10, 1180, 38)

    g_sim = d.vertex("1. Fixed simulation steps (0 to 8 per frame, 1/120 s each)", m2.GROUP + "fillColor=#F7F8FA;strokeColor=#D5DAE1;", 30, 60, 560, 580)
    g_view = d.vertex("2. Once per frame, after the steps (game/vespera/)", m2.GROUP + "fillColor=#F3FAF5;strokeColor=#8BCB9F;", 630, 60, 580, 335)
    g_render = d.vertex("3. Renderer::render_frame (src/render/)", m2.GROUP + "fillColor=#F6F9FF;strokeColor=#9DB8F2;", 630, 440, 580, 355)

    poll = d.vertex(f"<b>{mono('window.poll_events')} + {mono('gamepad.poll')}</b><br><small>once per frame, before the steps</small>",
                    m2.STEP, 25, 42, 510, 56, g_sim)
    mapper = d.vertex(f"<b>{mono('ActionMapper::map(input, CaptureState)')}</b><br><small>move, aim (stick or cursor, last device wins), fire<br>a device ImGui has captured contributes nothing</small>",
                      m2.STEP, 25, 128, 510, 72, g_sim)
    ray = d.vertex(f"<b>{mono('view.cursor_ray_in_play_field(cursor)')}</b><br><small>through the last frame's camera, into play-field coordinates</small>",
                   m2.STEP, 25, 232, 510, 60, g_sim)
    step = d.vertex(f"<b>{mono('Sandbox::step(actions, ray, dt)')}</b><br><small>"
                    "rail distance += speed × dt, wrapping · ship moves, clamped to the field<br>"
                    "enemy weaves · resolve_aim → the aim point on z = 60<br>"
                    "fire_rings, fire_shots on banked timers<br>"
                    f"{mono('BulletPool::step')}: move, age, hit test where z crosses 0, bounds<br>"
                    f"shots: {mono('remove_within')}(enemy, 2 m)</small>",
                    m2.STEP, 25, 324, 510, 150, g_sim)
    end = d.vertex(mono("input.end_step()") + "<br><small>clears edges and deltas</small>", m2.CODE, 25, 506, 510, 52, g_sim)
    d.edge(m2.FLOW, poll, mapper, "InputState", g_sim)
    d.edge(m2.FLOW, mapper, ray, "Actions", g_sim)
    d.edge(m2.FLOW, ray, step, "ray", g_sim)
    d.edge(m2.FLOW, step, end, "", g_sim)

    ui = d.vertex(f"<b>{mono('imgui.new_frame')} → {mono('draw_sandbox_panel')} → {mono('ImGui::Render()')}</b><br><small>sliders write SandboxSettings and ChaseCamera directly</small>",
                  m2.STEP, 25, 42, 530, 62, g_view)
    build = d.vertex(f"<b>{mono('SandboxView::build(sandbox, camera, alpha, ...)')}</b><br><small>"
                     f"one RailFrame at {mono('lerp_wrapped')}(previous, current, α): the rigid play field<br>"
                     "chase camera in that frame · bullets and shots at p + v × (α − 1) × step<br>"
                     "lines for the field, ship, enemy, shots, reticule, into reused vectors</small>",
                     m2.STEP, 25, 134, 530, 96, g_view)
    packet = d.vertex("<b>RenderPacket</b><br><small>View (view-projection, camera right and up) · span&lt;LineVertex&gt;<br>span&lt;BulletInstance&gt; · ImDrawData*</small>",
                      m2.TERMINAL, 25, 258, 530, 60, g_view)
    d.edge(m2.FLOW, ui, build, "ImDrawData*", g_view)
    d.edge(m2.FLOW, build, packet, "", g_view)

    upload = d.vertex("<b>Transient buffers from the packet's spans</b><br><small>filled through the command list before any scope opens</small>",
                      m2.STEP, 25, 42, 530, 56, g_render)
    scene = d.vertex(f"<b>Scene scope</b>: color and a transient {mono('depth32_float')}, both cleared<br><small>"
                     "LinePass: static lines (the landscape), then dynamic lines, depth tested<br>"
                     "BulletPass: one instanced draw, no depth test, no depth write</small>",
                     m2.STEP, 25, 124, 530, 80, g_render)
    overlay = d.vertex("<b>Overlay scope</b>: color preserved, no depth target<br><small>sr::imgui_routine, whose pipeline has no depth format</small>",
                       m2.STEP, 25, 230, 530, 52, g_render)
    present = d.vertex("<b>Submit, present, wait</b> until at most buffer_count() − 1 frames are in flight",
                       m2.TERMINAL, 25, 300, 530, 40, g_render)
    d.edge(m2.FLOW, upload, scene, "", g_render)
    d.edge(m2.FLOW, scene, overlay, "", g_render)
    d.edge(m2.FLOW, overlay, present, "", g_render)

    d.edge(m2.FLOW, end, ui, "", points=[(610, 592), (610, 133)])
    d.edge(m2.FLOW, packet, upload, "")
    d.edge(m2.DASH, build, ray, "", points=[(598, 242), (598, 322)])

    d.vertex("<b>The packet is the boundary.</b> Nothing in vespera_game includes an sg header: only main.cpp creates the Vulkan context and hands it to Renderer::create.",
             m2.CALLOUT, 30, 660, 560, 56)
    d.vertex("<b>Once, at startup:</b> terrain and city generated around the rail (42,876 segments) and uploaded with set_static_lines.",
             m2.CALLOUT, 30, 729, 560, 56)

    d.write(drawio_path, "m3-frame")


if __name__ == "__main__":
    out = sys.argv[1]
    print(f"rail: {RAIL_LENGTH:.1f} m (the game logs 3407 m), tightest turn {RAIL_RADII.min():.1f} m, steepest |forward.y| {RAIL_SLOPE:.3f}")
    rail_figure(os.path.join(out, "m3-rail.png"))
    rigid_play_field(os.path.join(out, "m3-rigid-play-field.png"))
    interpolation(os.path.join(out, "m3-interpolation.png"))
    ring_fix(os.path.join(out, "m3-ring-fix.png"))
    build_m3_frame(os.path.join(out, "m3-frame.drawio"))
