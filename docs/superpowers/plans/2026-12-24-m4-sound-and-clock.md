# M4 Sound and Clock Implementation Plan

> Steps use checkbox (`- [ ]`) syntax for tracking.
>
> **For this project:** the owner implements the tasks (see the roadmap's "Working model").
> The assistant explains each task before it starts and reviews it after.
> CMake, presets and CI steps are the assistant's.
> Each task is implemented first and tested after (owner's preference, 2026-12-24).

**Goal:** a synthesized drum and bass loop plays, and the enemy's rings leave on its 16th notes, accented on the beat, without drifting from the audio.

**Architecture:**
- Engine: `src/audio/` (format, tempo, mixer, music clock), `src/gen/` (the drum loop), `src/platform/` (`AudioOutput`: WASAPI and ALSA, each owning its audio thread). None of it knows about rings or Vespera.
- Game: the tempo and drum pattern, firing on the grid, the beat pulse, the panel.
- Two atomics cross the threads: the stream origin out, the volume in.
- `Sandbox::step` receives its musical position in beats. It never reads a clock.

**Spec:** `docs/superpowers/specs/2026-12-24-m4-sound-and-clock-design.md` (approved 2026-12-24).
**Branch:** `m4-sound-and-clock`.

**Order:** Tasks 1 to 4 need no audio device, and after Task 4 the game already fires on the grid, silently. Tasks 5 and 6 add the devices, Task 7 connects them.

## Global Constraints

- Everything from M3 holds: warnings are errors, shaped-core pinned at `c6c96c7` and never modified in place, Windows and Linux equal, CI green on all three lanes, naming follows the existing code.
- The audio thread, once started, never locks, allocates, logs, or waits on another Vespera thread.
- Audio is 48 kHz, stereo, interleaved float.
- Times are seconds on `cc::current_time_steady_secs`, always `double`. Beats are `double`. A `float` runs out of precision within minutes.
- The simulation stays at `k_sim_step_secs = 1/120`, through `core::FixedStep`.
- Dependencies: `ole32` and `avrt` on Windows, `alsa` on Linux. Nothing else.
- Notes go to `docs/blog/notes/m4.md` as each task lands.

## Review Focus

1. **The origin's sign and the offset's sign.** Both are easy to get backwards and still sound plausible. Pinned in Task 3.
2. **The loop drifting from the grid**, by repeating a rounded length. Pinned in Task 2.
3. **A 16th firing twice** when the clock steps back, or a burst after a stall. Pinned in Task 4.
4. **Position 0 from WASAPI** before the stream runs: it looks like a reading and isn't one (measured, Task 5).
5. **Shutdown**: the audio thread is joined before the mixer it calls is destroyed, on every return path of `main`.

---

### Task 1: The drum loop

**Files:**
- Create: `src/audio/audio_format.h`, `src/gen/drum_loop.h`, `src/gen/drum_loop.cpp`
- Test: `tests/gen/test_drum_loop.cpp`

**Interfaces:**
- Consumes: `gen::hash`, `gen::hash_to_unit` (M3).
- Produces:
  ```cpp
  // audio_format.h
  namespace vespera::audio {
      constexpr int k_sample_rate   = 48'000;
      constexpr int k_channels      = 2;
      constexpr int k_beats_per_bar = 4;

      struct Tempo { double m_BeatsPerMinute = 174.0; };

      [[nodiscard]] constexpr double frames_per_beat(Tempo tempo) {
          return k_sample_rate * 60.0 / tempo.m_BeatsPerMinute;
      }

      struct Loop {
          cc::vector<float> m_Samples;            // mono, ceil(m_LengthFrames) of them
          double            m_LengthFrames = 0.0; // exact musical length; rarely a whole number
      };
  }

  // drum_loop.h
  namespace vespera::gen {
      struct DrumBar {              // velocity per 16th in [0, 1]; 0 is silent
          cc::fixed_array<float, 16> m_Kick;
          cc::fixed_array<float, 16> m_Snare;
          cc::fixed_array<float, 16> m_Hat;
      };

      [[nodiscard]] audio::Loop generate_drum_loop(std::uint64_t seed, audio::Tempo tempo, cc::span<const DrumBar> bars);
  }
  ```
- The constants live in `src/audio/` instead of the device header the spec sketched, so the generator and mixer don't include the platform layer.
- Voices, as a starting point; tune by ear:
  - kick: a sine falling from about 150 to 50 Hz in 50 ms, decaying over 200 ms. Accumulate the phase; `sin(2 pi f(t) t)` with a changing `f` gives the wrong pitch.
  - snare: a 180 Hz tone plus noise, decaying over 150 ms
  - hat: noise minus the previous noise sample (a crude high-pass), decaying over 40 ms
- Noise comes from `hash(sample_index, voice, seed)`, so a sample doesn't depend on what was generated before it.
- Hit `s` of the loop starts at `round(s x frames_per_beat / 4)`. A tail that runs past the end is cut off, and the last 5 ms fade linearly to 0.
- Clamp the sum to [-1, 1] at the end.

- [ ] **Step 1: Implement** `generate_drum_loop`.
- [ ] **Step 2: Write the test** `tests/gen/test_drum_loop.cpp`. Two bars at 174 BPM: kick on steps 0 and 10, snare on 4 and 12, hat on every even step.
  - `m_LengthFrames` within 1e-6 of `8 x 48000 x 60 / 174` (132,413.79); 132,414 samples
  - the same seed gives identical samples; another seed differs
  - every sample is finite and within [-1, 1]; the last one is within 1e-3 of 0
  - a loop with only a kick on step 8 is exactly silent before that step's start frame, and has a peak above 0.1 in the 50 ms after it
  - all velocities 0: all samples 0
- [ ] **Step 3: Run** the test. Expected: PASS.
- [ ] **Step 4: Notes** in `docs/blog/notes/m4.md`: phase accumulation, noise by index, why the length isn't whole.
- [ ] **Step 5: Commit** `gen: synthesized drum loop`.

---

### Task 2: The mixer

**Files:**
- Create: `src/audio/mixer.h`, `src/audio/mixer.cpp`
- Test: `tests/audio/test_mixer.cpp`

**Interfaces:**
- Consumes: `audio::Loop` (Task 1).
- Produces:
  ```cpp
  namespace vespera::audio {
      class Mixer {
      public:
          explicit Mixer(Loop loop);              // starts at frame 0 of repeat 0

          void render(cc::span<float> interleaved); // audio thread; overwrites, k_channels per frame
          void set_volume(float volume);            // any thread; clamped to [0, 1]

      private:
          Loop              m_Loop;
          std::int64_t      m_Frame       = 0; // next frame to render
          std::int64_t      m_Repeat      = 0;
          std::int64_t      m_RepeatStart = 0;
          std::int64_t      m_NextStart;
          cc::atomic<float> m_Volume{0.5f};
      };
  }
  ```
- Repeat `k` starts at `std::llround(k x m_LengthFrames)`, always computed from `k`. Two starts are 132,413 or 132,414 frames apart, so the read index stays inside the samples.
- The atomic makes `Mixer` immovable. It lives in `main` and the render callback refers to it.
- Relaxed ordering is enough for the volume: it's a single value that guards nothing else. Load it once per `render`.

- [ ] **Step 1: Implement** `Mixer`.
- [ ] **Step 2: Write the test** `tests/audio/test_mixer.cpp`:
  - a loop of 4 samples (1, 0, 0, 0) with length 3.4, volume 1: over 3,400 frames (1,000 repeats), the ones are at exactly `llround(k x 3.4)`, and nowhere else (Review Focus 2)
  - left equals right in every frame
  - rendering 10,000 frames in one call equals rendering them in chunks of 1, 7, 480 and 1,056
  - volume 0.5 halves the output; volume 0 gives zeros; a loop sample of 3 at volume 1 gives 1
  - an empty span changes nothing
- [ ] **Step 3: Run** the test. Expected: PASS.
- [ ] **Step 4: Commit** `audio: mixer with one loop`.

---

### Task 3: The music clock

**Files:**
- Create: `src/audio/music_clock.h`, `src/audio/music_clock.cpp`
- Test: `tests/audio/test_music_clock.cpp`

**Interfaces:**
- Consumes: `audio::Tempo` (Task 1).
- Produces:
  ```cpp
  namespace vespera::audio {
      class MusicClock {
      public:
          MusicClock(Tempo tempo, double start_host_secs); // beat 0 is heard at start_host_secs

          // once per frame, before its steps; not called without an audio device
          void update(double stream_origin_secs, double elapsed_secs);
          void set_offset_secs(double offset); // positive: the sound arrives later than the OS reports

          [[nodiscard]] double beats_at(double host_secs) const;
          [[nodiscard]] double error_secs() const; // device origin minus the clock's, at the last update

      private:
          Tempo  m_Tempo;
          double m_OriginSecs;
          double m_OffsetSecs = 0.0;
          double m_ErrorSecs  = 0.0;
      };

      // host time at which step i of num_steps ends, for a frame at now_secs; alpha read after FixedStep::advance
      [[nodiscard]] double step_end_secs(double now_secs, double alpha, int i, int num_steps, double step_secs);
  }
  ```
- `beats_at(t) = (t - m_OffsetSecs - m_OriginSecs) x bpm / 60`.
- `update`: `error = stream_origin - m_OriginSecs`. Above 50 ms either way, take the new origin. Otherwise add `error x (1 - exp(-elapsed / 0.1))`.
- `step_end_secs = now - (alpha + num_steps - 1 - i) x step`. It's a function so the contract has a test; `main` calls it in Task 4.

- [ ] **Step 1: Implement** `MusicClock` and `step_end_secs`.
- [ ] **Step 2: Write the test** `tests/audio/test_music_clock.cpp`, at 120 BPM (2 beats per second) unless stated:
  - no updates: start 100, `beats_at(100)` is 0 and `beats_at(103)` is 6
  - signs (Review Focus 1): an origin 10 ms later, settled for 2 s, gives fewer beats at the same time, by 0.02; an offset of +0.1 lowers `beats_at` by 0.2, and -0.1 raises it by 0.2
  - jitter: origins alternating by +3 and -3 ms at 60 updates per second for 5 s keep `beats_at` within 1 ms of the ideal
  - frame rate: a 20 ms error after 0.5 s of updates at 30 and at 240 per second gives the same result within 1e-9
  - drift: the origin moves 100 us earlier each second (a device 100 ppm fast) for 10 minutes at 60 updates per second; the clock stays within 0.1 ms of it
  - an error of 200 ms is taken over in one update
  - updates stop: the clock continues from where it was, without a jump
  - `step_end_secs`: with 3 steps and `alpha = 0.25`, consecutive steps are one step apart and the last ends at `now - 0.25 x step`; the first step of the next frame ends one step after the last of this one
- [ ] **Step 3: Run** the test. Expected: PASS.
- [ ] **Step 4: Notes**: the origin idea, why `beats_at(time)` and not `now()`, the time-based smoothing.
- [ ] **Step 5: Commit** `audio: music clock`.

---

### Task 4: Firing on the grid

**Files:**
- Modify: `game/vespera/sandbox.h`, `game/vespera/sandbox.cpp`, `game/vespera/sandbox_view.cpp` (the rings slider), `game/vespera/main.cpp`
- Test: `tests/game/test_sandbox.cpp`, `tests/game/test_sandbox_view.cpp`

**Interfaces:**
- Consumes: `audio::MusicClock`, `audio::step_end_secs` (Task 3).
- Changes:
  ```cpp
  // SandboxSettings: m_RingsPerSec goes, m_BulletSpeed changes
  int   m_BulletsPerRing   = 256;    // clamped to [1, 512]
  int   m_BulletsPerAccent = 512;    // the ring on each beat; clamped to [1, 512]
  int   m_RingsPerBeat     = 4;      // clamped to [0, 4]; 0 stops firing
  float m_BulletSpeed      = 21.75f; // 60 m in exactly 8 beats at 174 BPM

  // SandboxState
  double m_Beats = -1.0;             // the latest musical position; ignores steps back of up to one beat

  // Sandbox; beats is the musical position at the end of this step
  void step(const input::Actions& actions, const tg::ray3f& cursor_ray_in_playfield, double beats, float dt);
  void fire_rings(double beats);     // replaces fire_rings(float dt); m_RingTimer goes
  ```
- `fire_rings`:
  1. More than one beat behind `m_State.m_Beats`: store the new value and return. Behind or equal by less: return.
     Otherwise remember the previous value and store the new one, whether or not the enemy is alive.
  2. Return when the enemy is dead or `m_RingsPerBeat` is 0.
  3. `line = floor(beats x rings)`. Return when it's negative, or not larger than `floor(previous x rings)`.
  4. Fire one ring, with the accent count when `line` is a multiple of `m_RingsPerBeat`.
- Turn and cone still advance per ring, as in M3.
- `main.cpp`: a `MusicClock` created just before the loop, never updated yet. Each step gets `clock.beats_at(step_end_secs(now, stepper.alpha(), i, num_steps, k_sim_step_secs))`.

- [ ] **Step 1: Implement** the sandbox change, the panel's two sliders (`rings per beat`, `bullets per accent`) and the `main` change.
- [ ] **Step 2: Update the existing tests.**
  - `run(...)` derives beats itself: 0 for a sandbox at -1, otherwise `m_Beats` plus one step at 174 BPM (`174.0 / 60 / 120`)
  - one second (120 steps) crosses lines 0 to 11: exactly `3 x 512 + 9 x 256 = 3,840` bullets
  - the clamp: both counts 100,000, 12 steps cross lines 0 and 1: 1,024 bullets
  - the shots case stops the pattern with `m_RingsPerBeat = 0`
  - the safe-spot case stays as it is; `test_sandbox_view.cpp` passes beats
- [ ] **Step 3: Add the new cases** (Review Focus 3), stepping with hand-made beats:
  - one bar, beats 0 to 3.97 in steps of 1/32: 16 rings, `4 x 512 + 12 x 256 = 5,120` bullets
  - beats 1.0, 0.99, 1.0, 1.01: one ring
  - beats 0, then 5.0: two rings, both accents (1,024); then 5.3: one more of 256
  - beats from -0.5 up to -0.01: nothing
  - beats 10.0, then 5.0: no ring on the second; then 5.3: one. Without this rule, a pause of the whole process (a debugger, system sleep) can silence the enemy for as long as the pause lasted.
  - the enemy dies and returns: no ring while it's gone, and the first one back lands on a line
  - after 10 s with the defaults: at least 10,000 live bullets for the next 10 s, none dropped
- [ ] **Step 4: Run** all tests. Expected: PASS. A simulation of this pattern (2026-12-24, Python, 40 s) gave 10,656 to 11,520 live bullets after the first 10 s, and 41 hits on a centred ship within 20 s.
- [ ] **Step 5: Look at it**: rings come evenly, with a denser one every fourth.
- [ ] **Step 6: Commit** `game: fire on the 16ths`.

---

### Task 5: Audio output on Windows

**Files:**
- Create: `src/platform/audio_output.h`, `src/platform/windows/audio_output_windows.cpp`
- Test: `tests/platform/test_audio_output.cpp`
- Modify (assistant): `CMakeLists.txt`

**Interfaces:**
- Consumes: `audio::k_sample_rate`, `audio::k_channels`.
- Produces:
  ```cpp
  namespace vespera::platform {
      using AudioRender = cc::unique_function<void(cc::span<float>)>; // interleaved; audio thread

      class AudioOutput {
      public:
          static cc::result<AudioOutput> start(AudioRender render); // error without a device
          ~AudioOutput(); // stops the stream and joins the thread

          AudioOutput             (AudioOutput&&) noexcept;
          AudioOutput& operator = (AudioOutput&&) noexcept;
          AudioOutput             (const AudioOutput&) = delete;
          AudioOutput& operator = (const AudioOutput&) = delete;

          // host time at which frame 0 is heard; empty until the first reading
          [[nodiscard]] cc::optional<double> stream_origin_secs() const;
          [[nodiscard]] bool                 lost() const;
          [[nodiscard]] int                  underruns() const;

      private:
          struct Impl;
          explicit AudioOutput(cc::unique_ptr<Impl>&& impl);
          cc::unique_ptr<Impl> m_Impl;
      };
  }
  ```
- **The thread opens the device itself**, so COM is initialized and released on one thread. `start` waits until the thread reports success or an error, then returns. A `std::binary_semaphore` in `Impl` does it. This is before the audio loop, so waiting is allowed.
- **When opening fails**, `start` joins the thread before it returns the error: a `cc::native_thread` must be joined before it's destroyed. CI has no audio device, so this is the only path it runs.
- Opening, in this order: `CoInitializeEx` (multithreaded), default render endpoint, `IAudioClient::Initialize`, `SetEventHandle`, `GetBufferSize`, the render client and `IAudioClock`, `AvSetMmThreadCharacteristicsW(L"Pro Audio")`, a first buffer from `render`, `Start`.
  - Flags: `EVENTCALLBACK | AUTOCONVERTPCM | SRC_DEFAULT_QUALITY`, both durations 0.
  - Format: a plain `WAVEFORMATEX` with `WAVE_FORMAT_IEEE_FLOAT`, 2 channels, 48 kHz, 32 bits.
- The loop: wait for the event with a 200 ms timeout, check the stop flag, read the padding, fill `buffer size - padding` frames, read the position.
- Any failed call: set `lost` and end the thread. An invalidated device shows up as `AUDCLNT_E_DEVICE_INVALIDATED`.
- Stopping: set the flag, signal the event, join, and only then close the event.
- **Measured on the dev machine with a throwaway program (2026-12-24, built-in 48 kHz stereo device):**
  - buffer 1,056 frames, period 10 ms, `GetFrequency` 384,000: units are bytes here, so always divide by it
  - the first two readings are position 0, and their origin is wrong by up to 10 ms. **Skip position 0** (Review Focus 4).
  - after that the origin stays within 0.05 ms for 3 s
  - an underrun freezes the position, and the origin moves later by the length of the gap. The clock follows it, which is right: the music really did pause.
  - in normal running the padding never fell below 576. **Padding 0 after the first buffer is an underrun.** Count it once per gap.
  - `platform_windows.h` followed by `mmdeviceapi.h`, `audioclient.h` and `avrt.h` compiles, despite its `NO...` macros

- [ ] **Step 1 (assistant):** compile `audio_output_windows.cpp` with `-Wno-language-extension-token` (`__uuidof` is an extension, and `-Wpedantic` flags it); link `ole32` and `avrt`; give `platform_test_audio_output` a 30 s timeout and skip code 77.
- [ ] **Step 2: Implement** the WASAPI backend.
- [ ] **Step 3: Write the test** `tests/platform/test_audio_output.cpp`. `render` writes zeros and counts frames in an atomic.
  - `start` fails: log the error, return 77
  - an origin arrives within 1 s; for the next 2 s, readings every 10 ms stay within 50 ms of the first; log the spread and the underruns
  - more than 1.5 s of frames were rendered; not lost
  - after destruction the frame count no longer changes
  - `start` and destroy right away, 10 times: no hang
- [ ] **Step 4: Run** the test in `win-clang` and `win-clang-debug`. Expected: PASS, not skipped: a broken backend also returns 77.
- [ ] **Step 5: Notes**: the thread's life, the measurements above against your own.
- [ ] **Step 6: Commit** `platform: WASAPI audio output`. Linux doesn't link this test until Task 6, so open the pull request after that.

---

### Task 6: Audio output on Linux

**Files:**
- Create: `src/platform/linux/audio_output_alsa.cpp`
- Modify (assistant): `CMakeLists.txt`, `.github/workflows/ci.yml`, `docs/building.md`

**Interfaces:** `AudioOutput` from Task 5, unchanged. The same test covers it.

- Open `"default"` for playback, then `snd_pcm_set_params`: `SND_PCM_FORMAT_FLOAT_LE`, interleaved, 2 channels, 48 kHz, soft resampling on, 40 ms latency.
- The loop: `snd_pcm_wait` with a 200 ms timeout, check the stop flag, render at most `snd_pcm_avail_update` frames (up to 480), `snd_pcm_writei`, read the delay. `writei` may write fewer frames than asked; write the rest before rendering more.
  Never write more than is available: a blocking write to a stalled sink would hang the join at shutdown.
- **The origin**: right after a successful `snd_pcm_delay`, and only while the state is `SND_PCM_STATE_RUNNING`: `now - (frames written - delay) / 48000`. Skip it when `frames written - delay` isn't positive.
- An error from the wait, the available count or the write: count `-EPIPE` as an underrun, call `snd_pcm_recover`, and write any frames still pending again. If recovering fails, set `lost` and end the thread.
- Priority: `pthread_setschedparam` with `SCHED_FIFO`; ignore a refusal.
- Stopping: set the flag and join; the thread calls `snd_pcm_drop` and `snd_pcm_close`. The flag is seen within 200 ms.

- [ ] **Step 1 (assistant):** `pkg_check_modules(ALSA REQUIRED IMPORTED_TARGET alsa)` and link it; `libasound2-dev` in CI; `building.md` for Ubuntu (`libasound2-dev`) and Arch (`alsa-lib`, plus `pipewire-alsa` if `default` doesn't reach PipeWire).
- [ ] **Step 2: Implement** the ALSA backend.
- [ ] **Step 3: Run** the test on the Omarchy machine, with `linux-clang` and `linux-clang-asan`. Expected: PASS, not skipped. Note the origin's spread. If LeakSanitizer reports ALSA's cached configuration, call `snd_config_update_free_global` after closing, and after a failed open: that path runs in CI's ASan lane.
- [ ] **Step 4: Commit** `platform: ALSA audio output`.
- [ ] **Step 5 (assistant):** open a draft pull request and check all three CI lanes. Expected: the audio test is skipped there, everything else passes. If a runner does have a device and the test is unreliable on it, decide then.

---

### Task 7: Sound in the game

**Files:**
- Modify: `game/vespera/main.cpp`, `game/vespera/sandbox_view.h`, `game/vespera/sandbox_view.cpp`
- Test: `tests/game/test_sandbox_view.cpp`

**Interfaces:**
- Consumes: everything above.
- Produces:
  ```cpp
  namespace vespera::game {
      // 1 on the beat, falling to 0 before the next; 0 before beat 0
      [[nodiscard]] float beat_pulse(double beats);

      // what the panel shows and edits; main applies the edits to the mixer and the clock
      struct AudioPanel {
          float  m_Volume       = 0.5f;
          float  m_OffsetMs     = 0.0f; // -300 to 300
          bool   m_DeviceClock  = false; // false: running on system time
          double m_ClockErrorMs = 0.0;
          int    m_Underruns    = 0;
      };

      void draw_sandbox_panel(Sandbox& sandbox, ChaseCamera& camera, AudioPanel& audio, double frame_secs, int steps_this_frame);
  }
  ```
- `main.cpp`, after the landscape is generated and in this order: the loop, the `Mixer`, `AudioOutput::start` with a callback into the mixer, the `MusicClock`, `previous`. Later objects are destroyed first, so the thread is joined while the mixer still exists, on every `return` (Review Focus 5).
- No device: log a warning and carry on with an empty `cc::optional<AudioOutput>`.
- Each frame, before the steps: when there is an origin and the device isn't lost, `clock.update(origin, now - previous)`. When `lost` turns true, log it once.
- `beat_pulse(b) = (1 - fract(b))^4` is a good start. The enemy's drawn radius grows by up to 35 percent with it; its hit sphere doesn't change.
- The panel shows bar and beat counted from 1, and a marker whose brightness is the pulse, so it also works while the enemy is dead.

- [ ] **Step 1: Implement** the pulse, the panel and the `main` wiring.
- [ ] **Step 2: Write the test** in `test_sandbox_view.cpp`: `beat_pulse` is 1 at 0 and at 8, falls between 8.0, 8.25 and 8.5, is within [0, 1] everywhere, and is 0 at -0.5.
- [ ] **Step 3: Run** all tests in `win-clang`. Expected: PASS, `game_runs` included.
- [ ] **Step 4: Check by hand on Windows:**
  - the loop plays without clicks, the seam included
  - with the offset set, the pulse and the denser rings sit on the beat, at the start and after 10 minutes
  - moving the offset moves the pulse; moving it up pauses firing briefly
  - the volume works, and 0 is silent
  - the clock error settles below 1 ms and underruns stay at 0 in normal play
  - dragging the window for a few seconds: no burst of rings, and still on the beat afterwards
  - unplugging or disabling the device: one warning, and the game keeps firing on system time
  - starting with no device enabled: the game plays silently
  - note the offset you ended up with, per device
- [ ] **Step 5: Check by hand on Linux** (Omarchy): the same list. SteamOS when it's at hand.
- [ ] **Step 6: The gamepad check still owed from M3**: left stick moves, right stick aims and fires past half deflection.
- [ ] **Step 7: Commit** `game: music and beat pulse`.

---

### Task 8: Notes and blog post

**Files:**
- Modify: `docs/blog/notes/m4.md`, `docs/blog/000-why-build-an-engine.md` (link the post)
- Create: `docs/blog/004-sound-and-clock.md`, images under `docs/blog/images/m4-*`

- [ ] **Step 1:** Make sure the notes cover: one number between the threads instead of a pair; `beats_at(time)`; the silent clock being the same clock; loop starts from the grid; the step contract; what an underrun does to the origin; the measured spread and offsets.
- [ ] **Step 2:** The owner drafts the post; the assistant fact-checks it and adds diagrams (candidates: the data flow between the threads, one frame's steps on the beat grid, the origin through an underrun).
- [ ] **Step 3: Commit** `docs: M4 notes and blog post`.
- [ ] **Step 4:** CI green on all three lanes, then merge the pull request.
