"""The M4 blog diagrams.

- m4-drum-pattern.png: the drum loop's pattern, read from make_drum_bars in game/vespera/main.cpp
- m4-voices.png: one hit of each synth voice, ported from src/gen/drum_loop.cpp (and gen::hash for the noise)
- m4-envelope.png: the exponential envelope all three voices share, and how long each hit lasts against the 16th grid
- m4-steps-on-grid.png: one frame's steps, each asking for the beats at its own end (audio::step_end_secs),
  and 0.4 s of steps against the 16th grid, firing as Sandbox::fire_rings does
- m4-underrun.png: the device's origin through two underruns, and the music clock following it (audio::MusicClock::update)
- m4-threads.drawio / m4-threads.png: what crosses between the main thread and the audio thread
  (src/platform/audio_output.h, game/vespera/main.cpp)

Regenerate from this directory with:
    uv run --with matplotlib --with numpy --with pillow python m4-diagrams.py .
The .drawio file is written by this script; export it to PNG with draw.io desktop:
    draw.io -x -f png -s 2 -b 16 -o m4-threads.png m4-threads.drawio
The draw.io helpers and palette come from m2-diagrams.py; the plot style matches m3-diagrams.py.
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
from matplotlib.patches import FancyBboxPatch

_spec = importlib.util.spec_from_file_location("m2", os.path.join(os.path.dirname(os.path.abspath(__file__)), "m2-diagrams.py"))
m2 = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(m2)

SURFACE, TEXT, TEXT2, GRID = "#ffffff", "#191919", "#666666", "#e6e6e6"
BLUE, ORANGE, GREEN = "#257de0", "#f47230", "#2e9e4f"
BAND = "#eef1f5"

plt.rcParams.update({
    "figure.facecolor": SURFACE, "axes.facecolor": SURFACE,
    "axes.edgecolor": "#bdbdbd", "axes.labelcolor": TEXT2, "axes.titlecolor": TEXT,
    "xtick.color": TEXT2, "ytick.color": TEXT2, "text.color": TEXT,
    "axes.grid": True, "grid.color": GRID, "grid.linewidth": 0.8,
    "axes.spines.top": False, "axes.spines.right": False,
    "font.size": 12, "axes.titlesize": 14, "axes.titleweight": "bold", "axes.titlelocation": "left",
    "legend.frameon": False,
})

# the game's numbers (game/vespera/main.cpp, src/core/fixed_step.h, src/audio/music_clock.cpp, game/vespera/sandbox.h)
BPM = 174.0
STEP = 1.0 / 120.0
MAX_STEPS = 8
RINGS_PER_BEAT = 4
MAX_ERROR = 0.050
SMOOTHING = 0.100


# ---------------------------------------------------------------- the two threads

def build_m4_threads(drawio_path):
    d = m2.Doc()
    mono = "<font face='Courier New'>{}</font>".format
    d.vertex("Vespera: what crosses between the main thread and the audio thread", m2.TITLE, 30, 10, 1180, 38)

    g_main = d.vertex("Main thread, once per frame (game/vespera/main.cpp)", m2.GROUP + "fillColor=#F7F8FA;strokeColor=#D5DAE1;", 30, 60, 500, 520)
    g_audio = d.vertex("Audio thread, paced by the device (src/platform/)", m2.GROUP + "fillColor=#FFF8F2;strokeColor=#F0B48A;", 710, 60, 500, 520)

    panel = d.vertex(f"<b>Panel edits</b><br><small>{mono('mixer.set_volume')} · {mono('music_clock.set_offset_secs')}</small>",
                     m2.STEP, 25, 42, 450, 62, g_main)
    update = d.vertex(f"<b>{mono('music_clock.update(origin, now - previous)')}</b><br><small>"
                      "only when there is an origin and the device isn't lost;<br>otherwise the clock runs on as it was</small>",
                      m2.STEP, 25, 150, 450, 78, g_main)
    beats = d.vertex(f"<b>{mono('music_clock.beats_at(step_end_secs(...))')}</b><br><small>per step, at that step's own end time</small>",
                     m2.STEP, 25, 274, 450, 72, g_main)
    step = d.vertex(f"<b>{mono('Sandbox::step(actions, ray, beats, dt)')}</b><br><small>"
                    "fire_rings: a ring per 16th crossed, an accent on the beat<br>"
                    "SandboxView: the enemy pulses with beat_pulse(beats)</small>",
                    m2.TERMINAL, 25, 392, 450, 96, g_main)
    d.edge(m2.FLOW, update, beats, "", g_main)
    d.edge(m2.FLOW, beats, step, "beats", g_main)

    wait = d.vertex("<b>Wait for room</b><br><small>WASAPI event, or snd_pcm_wait (200 ms timeout)</small>",
                    m2.STEP, 25, 42, 450, 62, g_audio)
    render = d.vertex(f"<b>{mono('Mixer::render(span)')}</b><br><small>"
                      "the loop, repeat k starting at llround(k × length)<br>times the volume, loaded once per call</small>",
                      m2.STEP, 25, 150, 450, 78, g_audio)
    write = d.vertex("<b>Hand the frames to the device</b><br><small>ReleaseBuffer, or snd_pcm_writei (never more than there is room for)</small>",
                     m2.STEP, 25, 274, 450, 72, g_audio)
    origin = d.vertex(f"<b>{mono('origin = t − frames heard / 48,000')}</b><br><small>"
                      "t and the frames heard, read together:<br>"
                      "GetPosition (skipping position 0), or written − snd_pcm_delay</small>",
                      m2.STEP, 25, 392, 450, 96, g_audio)
    d.edge(m2.FLOW, wait, render, "", g_audio)
    d.edge(m2.FLOW, render, write, "", g_audio)
    d.edge(m2.FLOW, write, origin, "", g_audio)
    d.edge(m2.FLOW + "exitX=1;exitY=0.5;entryX=1;entryY=0.5;", origin, wait, "", points=[(1198, 500), (1198, 133)])

    # what crosses: atomics only
    blue = "strokeColor=#257DE0;fontColor=#257DE0;"
    orange = "strokeColor=#F47230;fontColor=#F47230;"
    d.edge(m2.FLOW + blue + "exitX=1;exitY=0.5;entryX=0;entryY=0.3;", panel, render, "", points=[(560, 133), (560, 233)])
    d.edge(m2.FLOW + orange + "exitX=0;exitY=0.5;entryX=1;entryY=0.75;", origin, update, "", points=[(680, 500), (680, 269)])
    label = m2.LEGEND + "align=center;fontSize=13;"
    d.vertex(f"<b>volume</b><br>{mono('atomic&lt;float&gt;')}", label + "fontColor=#257DE0;", 566, 160, 108, 46)
    d.vertex(f"<b>origin</b><br>{mono('atomic&lt;double&gt;')}<br>NaN: none yet", label + "fontColor=#F47230;", 566, 330, 108, 64)
    d.vertex(f"also read each frame:<br>lost, underruns<br>{mono('atomic&lt;bool&gt;')}, {mono('&lt;int&gt;')}", label + "fontSize=12;", 554, 470, 118, 70)

    d.vertex("<b>The audio thread never locks, allocates, logs or waits</b> on another Vespera thread once it runs. "
             "One number crosses back, not a pair: a position and its time published separately could be read from two different updates.",
             m2.CALLOUT, 30, 600, 560, 76)
    d.vertex(f"<b>Startup and shutdown:</b> {mono('AudioOutput::start')} waits on a semaphore until the device is open. "
             "The mixer is declared before the output in main, so on every return the stop flag is set and the thread joined before the mixer goes away.",
             m2.WARN, 650, 600, 560, 76)

    d.write(drawio_path, "m4-threads")


# ---------------------------------------------------------------- one frame's steps on the beat grid

def step_end_secs(now, alpha, i, num_steps):
    """audio::step_end_secs"""
    return now - (alpha + num_steps - 1 - i) * STEP


def simulate_frames(frame_times):
    """FixedStep::advance + step_end_secs for each frame; returns (now, alpha, [step ends]) per frame."""
    banked, previous, frames = 0.0, frame_times[0], []
    for now in frame_times[1:]:
        banked += now - previous
        if banked > MAX_STEPS * STEP:
            banked, n = 0.0, MAX_STEPS
        else:
            n = int(math.floor(banked / STEP))
            banked -= n * STEP
        alpha = banked / STEP
        frames.append((now, alpha, [step_end_secs(now, alpha, i, n) for i in range(n)]))
        previous = now
    return frames


def fires(step_times, origin=0.0):
    """Sandbox::fire_rings: the step fires when floor(beats × rings_per_beat) moved past the previous step's."""
    fired, previous = [], -1.0
    for t in step_times:
        beats = (t - origin) * BPM / 60.0
        if beats <= previous:
            continue
        line = math.floor(beats * RINGS_PER_BEAT)
        if line >= 0 and line > math.floor(previous * RINGS_PER_BEAT):
            fired.append((t, line))
        previous = beats
    return fired


def steps_on_grid(out):
    fig, (top, bottom) = plt.subplots(2, 1, figsize=(12, 8.2), dpi=150, gridspec_kw=dict(height_ratios=[1.0, 1.25]))

    # top: one frame with three steps
    alpha, n, now = 0.4, 3, 0.0
    ends = [step_end_secs(now, alpha, i, n) * 1000 for i in range(n)]
    top.grid(False)
    top.spines["left"].set_visible(False)
    top.set_yticks([])
    for i, e in enumerate(ends):
        top.add_patch(FancyBboxPatch((e - STEP * 1000, 0.35), STEP * 1000, 0.5, boxstyle="round,pad=0,rounding_size=0.4",
                                     facecolor="#EEF4FF", edgecolor="#9DB8F2"))
        top.text(e - STEP * 500, 0.6, f"step {i}", ha="center", va="center", fontsize=11)
        top.plot(e, 0.35, "o", color=BLUE, ms=8, zorder=3)
        top.text(e, 0.12, f"beats_at({e:+.1f} ms)", ha="center", va="top", fontsize=10, color=BLUE, family="monospace")
    top.axvline(now, color=GREEN, lw=1.5, ls=(0, (5, 4)))
    top.text(now, 1.08, "now", ha="center", fontsize=11, color=GREEN)
    top.annotate("", xy=(now, 0.95), xytext=(ends[-1], 0.95), arrowprops=dict(arrowstyle="<->", color=TEXT2, lw=1))
    top.text((now + ends[-1]) / 2, 1.02, "α × step", ha="center", fontsize=10.5, color=TEXT2)
    top.set_xlim(ends[0] - STEP * 1000 - 2, 6)
    top.set_ylim(-0.25, 1.25)
    top.set_xlabel("host time (ms)")
    top.set_title(f"One frame, {n} steps, α = {alpha}: step i ends at now − (α + {n} − 1 − i) × step")

    # bottom: 0.4 s of frames at about 60 Hz with jitter, against the 16th grid at 174 BPM
    rng = np.random.default_rng(4)
    frame_times = np.cumsum(np.concatenate([[-0.06], rng.uniform(0.012, 0.022, 45)]))  # start before beat 0, as the game does
    frames = simulate_frames(frame_times)
    t0, t1 = 0.0, 0.4
    sixteenth = 60.0 / BPM / RINGS_PER_BEAT
    for k in range(int(t1 / sixteenth) + 1):
        x = k * sixteenth * 1000
        bottom.axvline(x, color="#bdbdbd" if k % RINGS_PER_BEAT else TEXT2, lw=1.0 if k % RINGS_PER_BEAT else 1.8, zorder=0)
    bottom.grid(False)
    bottom.set_yticks([2, 1, 0])
    bottom.set_yticklabels(["frames (now)", "each step at\nits own end", "every step\nat now"])

    for now, _, ends in frames:
        bottom.plot([now * 1000] * 2, [1.8, 2.2], color=GREEN, lw=1.5)
    own = [e for _, _, ends in frames for e in ends]
    flat = [now for now, _, ends in frames for _ in ends]
    bottom.plot(np.array(own) * 1000, [1] * len(own), "|", color=BLUE, ms=14, mew=1.2)
    bottom.plot(np.array(flat) * 1000, [0] * len(flat), "|", color=ORANGE, ms=14, mew=1.2)

    late_own = [(t - line * sixteenth) * 1000 for t, line in fires(own)]
    late_flat = [(t - line * sixteenth) * 1000 for t, line in fires(flat)]
    for t, _ in fires(own):
        bottom.plot(t * 1000, 1, "o", color=BLUE, ms=9, zorder=3)
    for t, _ in fires(flat):
        bottom.plot(t * 1000, 0, "o", color=ORANGE, ms=9, zorder=3)

    bottom.set_xlim(t0 * 1000, t1 * 1000)
    bottom.set_ylim(-0.6, 2.6)
    bottom.set_xlabel("host time (ms); grey lines: 16ths at 174 BPM (86 ms), dark: beats")
    bottom.set_title("0.4 s of frames at about 60 Hz: dots mark the step that fires a ring")
    bottom.text(0.0, -0.3,
                f"Each step at its own end: rings fire {min(late_own):.1f} to {max(late_own):.1f} ms after their 16th (always within one step, {STEP * 1000:.1f} ms).\n"
                f"Every step at now: {min(late_flat):.1f} to {max(late_flat):.1f} ms after, set by where the frames happen to fall.",
                transform=bottom.transAxes, fontsize=10.5, color=TEXT2, va="top")
    fig.tight_layout(rect=(0, 0.05, 1, 1))
    fig.savefig(out, facecolor=SURFACE)
    plt.close(fig)
    return late_own, late_flat


# ---------------------------------------------------------------- the origin through an underrun

def underrun(out):
    rate = 60.0
    t = np.arange(0.0, 1.6, 1.0 / rate)
    gaps = [(0.30, 0.030), (0.95, 0.080)]  # (start, length): 30 ms is smoothed, 80 ms is above the 50 ms jump threshold

    def device_origin(x):
        """While the device starves, the position stands still and host time doesn't: the origin moves later by the gap."""
        o = 0.0
        for start, length in gaps:
            o += np.clip(x - start, 0.0, length)
        return o

    origin_dev = np.array([device_origin(x) for x in t])
    clock, clock_origin, jump = 0.0, [], None
    for x, o in zip(t, origin_dev):  # MusicClock::update once per frame
        error = o - clock
        if abs(error) > MAX_ERROR and jump is None:
            jump = (x, o)
        clock = o if abs(error) > MAX_ERROR else clock + error * (1.0 - math.exp(-(1.0 / rate) / SMOOTHING))
        clock_origin.append(clock)
    clock_origin = np.array(clock_origin)

    fig, (top, bottom) = plt.subplots(2, 1, figsize=(12, 7.6), dpi=150, sharex=True)
    fine = np.linspace(0, 1.6, 2000)
    heard = fine - np.array([device_origin(x) for x in fine])
    top.plot(fine, fine, color="#bdbdbd", lw=1.2, ls=(0, (5, 4)), label="without underruns")
    top.plot(fine, heard, color=TEXT, lw=2, label="music heard")
    for start, length in gaps:
        for ax in (top, bottom):
            ax.axvspan(start, start + length, color=BAND, zorder=0)
        top.text(start + length / 2, start + 0.12, f"{length * 1000:.0f} ms\nwith nothing\nto play", ha="center", fontsize=10, color=TEXT2)
    top.set_ylabel("music heard (s of the loop)")
    top.set_title("An underrun: the music stops, host time doesn't")
    top.legend(loc="upper left")

    bottom.step(t, origin_dev * 1000, where="post", color=ORANGE, lw=2, label="device origin (what the audio thread publishes)")
    bottom.plot(t, clock_origin * 1000, "o-", color=BLUE, ms=3, lw=1.3, label="music clock's origin (updated once per frame, 60 Hz)")
    bottom.annotate("30 ms: below 50 ms, smoothed in\n(37% left after 0.1 s)", xy=(0.42, 21), xytext=(0.48, 55),
                    fontsize=10.5, color=TEXT, arrowprops=dict(arrowstyle="-|>", color=TEXT2, lw=1))
    bottom.annotate("more than 50 ms behind:\ntaken over in one update", xy=(jump[0], jump[1] * 1000), xytext=(1.12, 60),
                    fontsize=10.5, color=TEXT, arrowprops=dict(arrowstyle="-|>", color=TEXT2, lw=1))
    bottom.set_ylabel("origin (ms after the start)")
    bottom.set_xlabel("host time (s)")
    bottom.set_title("The origin moves later by the length of the gap, and the clock follows")
    bottom.legend(loc="upper left")
    bottom.text(0.0, -0.22, "A model, not a recording. On Windows the position freezes, so the published origin climbs through the gap, as drawn.\n"
                "On Linux the stream leaves RUNNING, so no origin is published until it recovers, and the next one is later by the gap.\n"
                "Either way beat 0 now lies later: the music really did pause.",
                transform=bottom.transAxes, fontsize=10.5, color=TEXT2, va="top")
    fig.tight_layout(rect=(0, 0.08, 1, 1))
    fig.savefig(out, facecolor=SURFACE)
    plt.close(fig)


# ---------------------------------------------------------------- the drum pattern

MAIN_CPP = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..", "game", "vespera", "main.cpp")
SUBDIVISION = 16  # gen::k_bar_subdivision


def load_pattern():
    """make_drum_bars from main.cpp, so the figure follows the game: (pattern per voice for one bar, number of bars)."""
    src = open(MAIN_CPP, encoding="utf-8").read()
    body = re.search(r"make_drum_bars\(\)\s*\{(.*?)\n    \}", src, re.S).group(1)
    pattern = {"Kick": [0.0] * SUBDIVISION, "Snare": [0.0] * SUBDIVISION, "Hat": [0.0] * SUBDIVISION}
    for voice, step, velocity in re.findall(r"bar\.m_(\w+)\[(\d+)\]\s*=\s*([\d.]+)f", body):
        pattern[voice][int(step)] = float(velocity)
    for start, stride, voice, velocity in re.findall(r"for \(int step = (\d+);.*?step \+= (\d+)\)\s*bar\.m_(\w+)\[step\]\s*=\s*([\d.]+)f", body, re.S):
        for step in range(int(start), SUBDIVISION, int(stride)):
            pattern[voice][step] = float(velocity)
    num_bars = re.search(r"return \{([^}]*)\}", body).group(1).count("bar")
    return pattern, num_bars


def drum_pattern(out):
    pattern, num_bars = load_pattern()
    steps = SUBDIVISION * num_bars
    sixteenth_ms = 60.0 / BPM / 4 * 1000
    length_frames = num_bars * 4 * 60.0 / BPM * 48000

    fig, ax = plt.subplots(figsize=(13, 3.4), dpi=150)
    ax.grid(False)
    for s in ax.spines.values():
        s.set_visible(False)
    voices = [("Kick", BLUE), ("Snare", ORANGE), ("Hat", GREEN)]
    for row, (voice, color) in enumerate(voices):
        y = len(voices) - 1 - row
        for step in range(steps):
            v = pattern[voice][step % SUBDIVISION]
            ax.add_patch(FancyBboxPatch((step + 0.08, y + 0.1), 0.84, 0.8, boxstyle="round,pad=0,rounding_size=0.12",
                                        facecolor=color if v > 0 else (BAND if (step // 4) % 2 == 0 else "#f7f8fa"),
                                        edgecolor="none", alpha=v if v > 0 else 1.0))
    for step in range(0, steps + 1, 4):
        ax.axvline(step, color=TEXT if step % SUBDIVISION == 0 else "#bdbdbd", lw=2.0 if step % SUBDIVISION == 0 else 1.0, zorder=0)
    ax.set_yticks([len(voices) - 1 - r + 0.5 for r in range(len(voices))])
    ax.set_yticklabels([v.lower() for v, _ in voices], fontsize=12)
    ax.set_xticks([s + 0.5 for s in range(0, steps, 4)])
    ax.set_xticklabels([f"bar {s // SUBDIVISION + 1}, beat 1" if s % SUBDIVISION == 0 else f"beat {s % SUBDIVISION // 4 + 1}"
                        for s in range(0, steps, 4)], fontsize=10)
    ax.tick_params(length=0)
    ax.set_xlim(-0.1, steps + 0.1)
    ax.set_ylim(-0.05, len(voices) + 0.05)
    ax.set_title(f"The M4 drum loop: {num_bars} bars of 16ths at {BPM:.0f} BPM, then it repeats")
    ax.text(0.0, -0.22, f"One cell is a 16th ({sixteenth_ms:.1f} ms), the same grid the enemy fires on. "
            f"The loop is {length_frames / 48000:.2f} s, {length_frames:,.2f} frames at 48 kHz:\n"
            f"not a whole number, so repeat k starts at llround(k × {length_frames:,.2f}). Pattern from make_drum_bars in game/vespera/main.cpp.",
            transform=ax.transAxes, fontsize=10.5, color=TEXT2, va="top")
    fig.tight_layout()
    fig.savefig(out, facecolor=SURFACE, bbox_inches="tight", pad_inches=0.25)
    plt.close(fig)


# ---------------------------------------------------------------- the synth voices and their envelope (src/gen/drum_loop.cpp)

SAMPLE_RATE = 48000
SEED = 3                                          # main.cpp, seed
TAU = {"kick": 0.060, "snare": 0.045, "hat": 0.012}
STEP_FRAMES = 4 * 60.0 / BPM * SAMPLE_RATE / SUBDIVISION
M64 = (1 << 64) - 1


def gen_hash(x, z, seed):
    """gen::hash (src/gen/hash.inl), splitmix64's finalizer on two coordinates."""
    h = seed ^ (((x & 0xFFFFFFFF) * 0x9E3779B97F4A7C15) & M64) ^ (((z & 0xFFFFFFFF) * 0xC2B2AE3D27D4EB4F) & M64)
    h ^= h >> 30
    h = (h * 0xBF58476D1CE4E5B9) & M64
    h ^= h >> 27
    h = (h * 0x94D049BB133111EB) & M64
    h ^= h >> 31
    return h


def audio_noise(index, voice):
    """audio_noise: [-1, 1) from the hash's top 24 bits."""
    return np.array([(gen_hash(int(i), voice, SEED) >> 40) / float(1 << 24) * 2.0 - 1.0 for i in index], dtype=np.float32)


def voice(name, start):
    """One hit at loop frame `start`, velocity 1, over its 7 tau window: (t in s, samples, envelope amplitude)."""
    tau = TAU[name]
    n = int(7.0 * tau * SAMPLE_RATE)                # hit_end
    t = np.arange(n) / SAMPLE_RATE
    env = np.exp(-t / tau)
    if name == "kick":                              # a sine falling from 150 to 50 Hz
        freq = 50.0 + 100.0 * np.exp(-t / 0.020)
        phase = np.cumsum(2.0 * np.pi * freq / SAMPLE_RATE)
        return t, 0.7 * np.sin(phase) * env, 0.7 * env
    noise = audio_noise(np.arange(start, start + n), 1 if name == "snare" else 2)
    if name == "snare":                             # 180 Hz sine plus noise rattle
        return t, 0.5 * (0.5 * np.sin(2.0 * np.pi * 180.0 * t) + 0.5 * noise) * env, 0.5 * env
    previous = np.concatenate([[0.0], noise[:-1]])  # hat: the difference of two noise samples keeps the hiss
    return t, 0.15 * (noise - previous) * env, 0.3 * env


def voices(out):
    first = {"kick": 0, "snare": 4, "hat": 0}       # the first step each voice plays in make_drum_bars
    recipes = {
        "kick": "0.7 · sin(phase) · env,  pitch 50 + 100 · exp(−t / 20 ms) Hz:  150 Hz falling to 50 Hz",
        "snare": "0.5 · (0.5 · sin(2π · 180 Hz · t) + 0.5 · noise) · env",
        "hat": "0.15 · (noise − previous noise) · env:  the difference removes the lows, the hiss stays",
    }
    colors = {"kick": BLUE, "snare": ORANGE, "hat": GREEN}
    fig, axes = plt.subplots(3, 1, figsize=(12, 9.2), dpi=150)
    for ax, name in zip(axes, ["kick", "snare", "hat"]):
        t, samples, amp = voice(name, int(round(first[name] * STEP_FRAMES)))
        ms = t * 1000
        ax.fill_between(ms, -amp, amp, color=BAND, zorder=0, label="envelope")
        ax.plot(ms, samples, color=colors[name], lw=0.7)
        ax.set_xlim(0, ms[-1])
        ax.set_ylim(-0.8, 0.8)
        ax.set_title(f"{name}: τ = {TAU[name] * 1000:.0f} ms, {ms[-1]:.0f} ms long (7 τ)")
        ax.text(0.99, 0.92, recipes[name], transform=ax.transAxes, ha="right", va="top", fontsize=10.5, color=TEXT2,
                bbox=dict(facecolor=SURFACE, edgecolor="none", pad=2))
        ax.set_ylabel("sample")
    axes[-1].set_xlabel("time since the hit (ms)")
    axes[0].legend(loc="lower right")
    fig.text(0.01, 0.01, "Velocity 1, before the loop is clamped to [−1, 1]. The noise is gen::hash of the frame's position in the loop "
             f"(seed {SEED}), so every repeat sounds the same.", fontsize=10.5, color=TEXT2)
    fig.tight_layout(rect=(0, 0.03, 1, 1))
    fig.savefig(out, facecolor=SURFACE)
    plt.close(fig)


def envelope(out):
    fig, ax = plt.subplots(figsize=(12, 5.2), dpi=150)
    sixteenth_ms = STEP_FRAMES / SAMPLE_RATE * 1000
    colors = {"kick": BLUE, "snare": ORANGE, "hat": GREEN}
    t = np.linspace(0, 0.45, 2000)
    for name, tau in TAU.items():
        end = 7 * tau
        tt = t[t <= end]
        ax.plot(tt * 1000, np.exp(-tt / tau), color=colors[name], lw=2, label=f"{name}, τ = {tau * 1000:.0f} ms")
        ax.plot(end * 1000, math.exp(-7), "o", color=colors[name], ms=7)
        ax.plot(tau * 1000, math.exp(-1), "o", color=colors[name], ms=7, mfc=SURFACE)
    ax.axhline(math.exp(-1), color="#bdbdbd", lw=1, ls=(0, (5, 4)), zorder=0)
    ax.text(447, math.exp(-1) + 0.02, "37% after τ (open circles)", ha="right", fontsize=10.5, color=TEXT2)
    ax.annotate("the hit ends at 7 τ: 0.09% left (filled circles)", xy=(420, 0.004), xytext=(255, 0.2),
                fontsize=10.5, color=TEXT, arrowprops=dict(arrowstyle="-|>", color=TEXT2, lw=1))
    for k in range(1, 6):
        ax.axvline(k * sixteenth_ms, color="#bdbdbd" if k % 4 else TEXT2, lw=1.0 if k % 4 else 1.8, zorder=0)
    ax.text(sixteenth_ms + 3, 0.93, f"next 16th\n({sixteenth_ms:.1f} ms)", fontsize=10, color=TEXT2, va="top")
    ax.text(4 * sixteenth_ms + 3, 0.93, "next beat", fontsize=10, color=TEXT2, va="top")
    ax.grid(axis="x", visible=False)
    ax.set_xlim(0, 450)
    ax.set_ylim(0, 1.03)
    ax.set_xlabel("time since the hit (ms)")
    ax.set_ylabel("envelope, exp(−t / τ)")
    ax.set_title("Every voice fades the same way: sample(t) = source(t) · exp(−t / τ)")
    ax.legend(loc="upper right", bbox_to_anchor=(1.0, 0.82))
    ax.text(0.0, -0.17, f"A hat (84 ms) is over before the next 16th; a snare (315 ms) and a kick (420 ms) ring on under the following hits "
            "and are summed with them.\nThe loop's last 5 ms also fade linearly to 0, so the seam doesn't click.",
            transform=ax.transAxes, fontsize=10.5, color=TEXT2, va="top")
    fig.tight_layout()
    fig.savefig(out, facecolor=SURFACE, bbox_inches="tight", pad_inches=0.25)
    plt.close(fig)


if __name__ == "__main__":
    out = sys.argv[1]
    drum_pattern(os.path.join(out, "m4-drum-pattern.png"))
    voices(os.path.join(out, "m4-voices.png"))
    envelope(os.path.join(out, "m4-envelope.png"))
    build_m4_threads(os.path.join(out, "m4-threads.drawio"))
    late_own, late_flat = steps_on_grid(os.path.join(out, "m4-steps-on-grid.png"))
    print(f"steps on grid: own end {min(late_own):.2f}..{max(late_own):.2f} ms late, at now {min(late_flat):.2f}..{max(late_flat):.2f} ms late")
    underrun(os.path.join(out, "m4-underrun.png"))
