# M4 Sound and clock: design

Date: 2026-12-24
Status: approved 2026-12-24
Roadmap: `docs/superpowers/specs/2026-11-16-vespera-engine-roadmap-design.md` (M4)

## Intent

M4 gives Vespera sound, and makes the music the game's clock.
A drum and bass loop plays, and the enemy's rings leave on its 16th notes.

What M4 exists to answer: **does the pattern feel tied to the music, and does it stay tied?**

The part to get right is the contract between the music clock and the simulation step.
The device code and the drum sound can be replaced later; every beat-synced system from M5 to M9 builds on that contract.

## Goals

1. Audio output on Windows (WASAPI) and Linux (ALSA) behind one interface, on its own thread.
2. A mixer playing one drum loop, synthesized at startup from a seed and parameters.
3. A music clock that answers "which beat is heard at host time T", and doesn't drift from the audio.
4. The enemy fires on the 16ths, with a bigger ring on each beat, keeping at least 10,000 bullets alive.
5. A manual latency offset in the panel, with a visible beat pulse to set it by.
6. Without an audio device the game plays the same, silently.
7. Windows and Linux equal, CI green on all three lanes, and the M4 blog post.

## Non-goals (for M4)

- Synth voices, a sequencer, break slicing, music that reacts to play (M7).
- Sound effects for shots, hits and explosions.
- WAV or any other audio file loading.
- Changing the tempo while playing.
- Pausing. The game has no pause today; when it gets one, it freezes music and simulation together (roadmap).
- Saving the latency offset: Vespera has no settings file yet.
- Following a change of the default audio device, or reopening a lost one. M5 revisits this for the headset.
- A bullet-pattern language (M9).

## Anti-goals

- An audio thread that locks, allocates, logs, or waits on another Vespera thread.
- Game code that reads the clock: musical time is an input to the simulation step, like `Actions`.
- A second time source that accumulates `dt` and slowly drifts from the music.
- A beat that fires twice, or a burst of rings after a stall.

## Constraints

- Everything from M3 holds: warnings are errors, shaped-core pinned at `c6c96c7` and never modified in place, the owner writes the C++, the assistant owns CMake, presets and CI.
- The simulation runs at a fixed 1/120 s step. `FixedStep` drops time beyond 8 steps per frame, so simulated time falls behind real time after a stall. Music doesn't.
- What the OS and shaped-core offer, checked 2026-12-24:
  - WASAPI `IAudioClock::GetPosition` returns the position of the sample playing now, plus the performance counter at that reading in 100 ns units. Position divided by `GetFrequency` is seconds. [Docs](https://learn.microsoft.com/en-us/windows/win32/api/audioclient/nf-audioclient-iaudioclock-getposition)
  - WASAPI shared mode is event driven with `AUDCLNT_STREAMFLAGS_EVENTCALLBACK` and both durations 0. [Docs](https://learn.microsoft.com/en-us/windows/win32/api/audioclient/nf-audioclient-iaudioclient-initialize)
  - `AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM` makes Windows convert Vespera's format to the device's. [Docs](https://learn.microsoft.com/en-us/windows/win32/coreaudio/audclnt-streamflags-xxx-constants)
  - ALSA `snd_pcm_delay` reports the delay of a running stream, and `snd_pcm_recover` restores it after an error. [Docs](https://www.alsa-project.org/alsa-doc/alsa-lib/group___p_c_m.html)
  - `cc::current_time_steady_secs` is `std::chrono::steady_clock`, which wraps the performance counter in MSVC's library. So the WASAPI timestamp and the game loop use the same clock.
  - `cc::native_thread` starts a named thread. `cc::fixed_ringbuffer` is not a cross-thread queue. shaped-core has no audio code and no WAV reader.

## Approaches

Taken with the owner on 2026-12-24.

**The drum loop.**
- **A (chosen): synthesized at startup.** No loader, no sample licence in a public repository, the exact tempo, and the same samples in every test run. It sounds plainer than a real break.
- B: a recorded WAV. Better sound now, for a loader, a licence and a tempo dictated by the file.

**What "on the beat" means.**
- **A (chosen): 16ths, accented on the beat.** 11.6 rings per second at 174 BPM, close to M3's 15, so the density carries over.
- B: beats only. 2.9 rings per second, about a quarter of M3's bullets.
- C: an editable 16-step pattern. Starts on work that belongs to M7 and M9.

**Latency calibration.**
- **A (chosen): a manual offset, not saved.**
- B: a saved offset, which needs the first settings file.
- C: a tap test, which also measures input latency and needs its own screen.

## Design

### Where the code goes

| Directory | What |
|---|---|
| `src/platform/audio_output.h` | the device interface; `windows/audio_output_wasapi.cpp`, `linux/audio_output_alsa.cpp` |
| `src/audio/` (new) | tempo, the mixer, the music clock |
| `src/gen/` | the drum loop generator |
| `game/vespera/` | the tempo and drum pattern, firing on the grid, the beat pulse, the panel additions |

### Data flow

```
audio thread:  device wants frames -> mixer fills them -> device plays
               device position -----> stream origin (host time of frame 0)
                                         |
main thread:   MusicClock <--------------+
               beats at each step's time -> Sandbox::step -> rings
```

Two values cross the threads, each a single atomic: the stream origin out, and the volume in.

### The device

```cpp
namespace vespera::platform {
    constexpr int k_audio_sample_rate = 48'000;
    constexpr int k_audio_channels    = 2;

    // fills interleaved stereo floats; runs on the audio thread
    using AudioRender = cc::unique_function<void(cc::span<float>)>;

    class AudioOutput {
    public:
        static cc::result<AudioOutput> start(AudioRender render);
        ~AudioOutput(); // stops the stream and joins the thread

        AudioOutput             (AudioOutput&&) noexcept;
        AudioOutput& operator = (AudioOutput&&) noexcept;
        AudioOutput             (const AudioOutput&) = delete;
        AudioOutput& operator = (const AudioOutput&) = delete;

        // host time (cc::current_time_steady_secs) at which frame 0 is heard; empty until the first reading
        [[nodiscard]] cc::optional<double> stream_origin_secs() const;
        [[nodiscard]] bool                 lost() const;
        [[nodiscard]] int                  underruns() const;

    private:
        struct Impl; // what the thread uses; its address stays put when AudioOutput moves
        explicit AudioOutput(cc::unique_ptr<Impl>&& impl);
        cc::unique_ptr<Impl> m_Impl;
    };
}
```

- **One format**: 48 kHz stereo float. The OS converts where the device differs, so there is no resampler in Vespera.
- **The device owns the thread.** The wait, COM setup and priority all differ per OS, so they stay behind the interface. The mixer is a plain function that tests can call without a device.
- **Priority is best effort**: MMCSS "Pro Audio" on Windows, `SCHED_FIFO` on Linux. If refused, keep the normal priority.
- **The stream origin** is computed once per buffer, from a frame position and the host time it was read at: `origin = host time - frame / 48000`.
  It stays nearly constant, and moves slowly when the device runs a little fast or slow:
  - WASAPI: the position in seconds is `position / frequency`, with the timestamp from the same call.
  - ALSA: frames written minus `snd_pcm_delay`, paired with a steady clock reading taken right after it.
  - Both already account for audio that is queued but not yet heard. **Nothing else subtracts the buffer length.**
- **Failure**: `start` returns an error when there is no device. When a running device disappears, the thread sets `lost` and ends. The main thread does the logging, once.
- **Underruns** are counted in an atomic and shown in the panel. ALSA recovers with `snd_pcm_recover`.

**Why the origin, and not the frame and time.** A pair must be read together: a new frame with an old time is a jump in the music, and preventing that takes a sequence counter with careful memory ordering.
The origin holds the same information in one `cc::atomic<double>`, with NaN for "no reading yet", so there is nothing to tear.

### The mixer and the loop

- `Mixer` holds the loop's samples, the tempo and a frame counter. `render(span)` adds the loop, applies the volume, clamps to [-1, 1] and advances the counter.
- Volume is one `cc::atomic<float>`.
- **Loop starts come from the musical grid.** At 174 BPM a beat is 16,551.72 frames, so a loop isn't a whole number of frames.
  Repeat `k` starts at `round(k x exact length)`, computed from `k` each time. Repeating a rounded length instead would drift away from the clock.
- The last few milliseconds of the loop fade out, so the seam doesn't click.
- **The generator** (`src/gen/`) is a pure function: seed, tempo, bars and a 16-step row each for kick, snare and hat go in, mono samples come out. The kick is a sine with falling pitch, the snare a tone plus noise, the hat high-passed noise.
  The rows and the tempo come from the game. Default: two bars at 174 BPM.

### The music clock

```cpp
namespace vespera::audio {
    struct Tempo {
        double m_BeatsPerMinute = 174.0;
    };

    class MusicClock {
    public:
        MusicClock(Tempo tempo, double start_host_secs); // beat 0 at start_host_secs

        void update(double stream_origin_secs, double elapsed_secs); // once per frame, before its steps
        void set_offset_secs(double offset);                         // the player's calibration

        [[nodiscard]] double beats_at(double host_secs) const;
    };
}
```

- **`beats_at(time)`, not `now()`.** Several steps can run in one frame, each with its own time, and M5 asks for OpenXR's predicted display time.
- The clock keeps its own origin and moves it towards the device's:
  - Under 50 ms apart, it closes the gap by `1 - exp(-elapsed / 0.1 s)`, which smooths jitter. Using elapsed time makes this the same at 30 and 240 frames per second.
  - Above that, it jumps.
- **Startup**: until the first reading, the clock assumes frame 0 is heard at `start_host_secs`. The first ring can come early by the output latency, after which the clock settles. Accepted.
- **The silent clock is the same clock without updates.** With no device, or after losing one, it keeps running on system time from where it was. There is no second implementation and no jump.
- The clock itself may step back slightly when corrected. Consumers that need monotonic time enforce it (see below).
- **Offset**: positive means the sound arrives later than the OS reports, as with a Bluetooth headset. It is subtracted from the time before converting to beats. A negative value compensates for a slow display.
  Raising it moves musical time back, so firing pauses for as long as the change.

### The clock and the step

The contract, for frame time `now` with `n` steps due:

- Step `i` (0 to n - 1) ends at `now - (alpha + n - 1 - i) x step`, with `alpha` read after `FixedStep::advance`.
- `main.cpp` passes `clock.beats_at(that time)` into `Sandbox::step`, next to the actions and the cursor ray.
- The sandbox never knows where the number came from. Tests pass made-up beats, and the same inputs replay the same run.

**Detecting a 16th**, in the sandbox:

- With `r` rings per beat, a step crosses a grid line when `floor(beats x r)` is larger than it was for the latest beat position seen, and isn't negative.
- The latest position ignores a step back of up to one beat, so a clock correction can't fire the same 16th twice.
  A larger step back, as after a debugger pause or system sleep, is adopted without firing. Otherwise the enemy would stay silent until the music caught up.
- **At most one ring per step.** After a stall that skipped several 16ths, the newest one fires and the rest are dropped. This is M3's "don't bank rings" rule.
- While the enemy is dead, grid lines pass unused. It returns on the grid.

Rings start on simulation steps, so a ring is up to 8.3 ms late, which moves it at most 18 cm in a spacing of about 1.9 m. Accepted for M4.

### The pattern

| Setting | M3 | M4 |
|---|---|---|
| rings | 15 per second | `m_RingsPerBeat` = 4, clamped to [0, 4]; 0 stops firing |
| bullets per ring | 256 | 256, and 512 on the beat (`m_BulletsPerAccent`) |
| bullet speed | 22 m/s | 21.75 m/s |

- An average of 320 bullets over 11.6 rings per second is 3,712 per second, against M3's 3,840. Scaling M3's measured 11,186 to 11,776 gives about 10,800 to 11,400 live bullets.
- **The speed also puts arrivals on the beat.** 60 m at 21.75 m/s takes 2.759 s, exactly 8 beats at 174 BPM. The widest bullets fly at an angle and arrive up to about 55 ms later. It holds only for the default tempo, distance and speed.

### The beat pulse and the panel

- The enemy swells briefly on every beat, driven by the beat position in `SandboxState`. No full-screen flash: at 174 BPM it would repeat 2.9 times per second, which is a photosensitivity concern.
- The panel gains volume, latency offset (-300 to 300 ms), bar and beat with a blinking marker, the clock's source (device or system time), its last error in ms, and underruns. The marker also works while the enemy is dead.
- What is drawn is one step behind `now`, plus the display's own delay. The offset absorbs both, because the player lines up what they see with what they hear.

### Lifetime

In `main.cpp`, in this order: `Engine`, ..., the landscape, the loop's samples and mixer, `AudioOutput`, `MusicClock`, the main loop.
Audio starts last, so nothing slow runs between the first sample and the first step.
Destruction runs in reverse: the audio thread is joined before the samples go, on the `--exit-after-steps` return as well.

### Build and CI (assistant)

- Windows links `ole32` and `avrt`. Linux finds `alsa` through pkg-config.
- CI installs `libasound2-dev`. `building.md` gains it for Ubuntu, and `alsa-lib` for Arch.
- The device test is allowed to skip with exit code 77, which only `game_runs` and the `render_*` tests may do today.

## Checks

- **mixer**: offline rendering; the same output for any buffer size; repeat 1,000 starts on the exact grid frame; no jump at the seam
- **generator**: the same seed gives the same samples; output within [-1, 1]; energy where the pattern has hits
- **music clock**, with made-up origins: jitter of a few ms is smoothed, the result doesn't depend on the frame rate, a device running 100 ppm fast is followed for 10 minutes, a large error jumps, no updates means system time, the offset has the right sign
- **sandbox**, with made-up beats: ring count and accents per bar, no double ring when time steps back, one ring after a stall, no ring before beat 0, at least 10,000 bullets with the defaults.
  `tests/game/test_sandbox.cpp` changes with it: `step` takes beats, and `m_RingsPerSec` is gone (ring rate, safe spot, ring clamp and shots cases); `test_sandbox_view.cpp` calls `step` too
- **device**: opens, plays 2 s of silence, and its origin stays within 50 ms after the first reading; prints the spread; skipped (77) without a device
- **`game_runs`** passes without an audio device
- **by hand, on Windows and on Linux**: the loop has no clicks, the pulse and rings stay on the beat for 10 minutes, the offset moves them, unplugging the device leaves the game running
- **by hand, still owed from M3**: the gamepad on screen

## Measured

- WASAPI on the dev machine (2026-12-24, a throwaway program): the origin stays within 0.05 ms, and an underrun freezes the position, so the origin moves later by the length of the gap. The clock follows it. Details in Task 5 of the plan.

## Not verified yet

- That ALSA's `default` device reaches PipeWire on SteamOS and Omarchy, and how accurate `snd_pcm_delay` is through it.
- That the CI runners have no audio device.
- How much latency each OS leaves unreported. The hand check gives a first number.

## Left to the builder

- Names and files inside the directories above.
- The drum sounds and the pattern.
- The clock's correction constants, within its checks.
- The ALSA buffer and period sizes. Start around 10 ms periods with 40 ms queued.
- How the beat pulse looks.

## Assistant's calls (owner may override)

- **No command or event queues yet.** The roadmap plans lock-free queues in both directions. M4 has nothing to send but one volume and one stream origin, so they arrive with M7's sequencer.
- **No pause in M4.**
- The device owns the audio thread, and the format is fixed at 48 kHz stereo float.
- A lost device stays lost until restart.
- 174 BPM, fixed at startup.
- Bullet speed 21.75 m/s, so rings arrive on the beat.
- At most one ring per step after a stall.
