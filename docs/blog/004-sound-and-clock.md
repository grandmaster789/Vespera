# M4: Sound and clock

![Vespera at the end of M4: rings of bullets fired on the 16ths of the music stream toward the ship over the wireframe city, with the sandbox panel's new Music section open: volume 0.5, offset 0 ms, the beat marker, bar 14, beat 2, the clock following the device with an error of 0.03 ms, and 0 underruns](images/m4-sound-and-clock.png)

[M3](003-flat-slice.md) ended with a sandbox that already had the shape of the game: a ship on a rail, a dense bullet pattern, live tuning, and a fixed 120 Hz simulation. What it did not have was any reason for the pattern to feel musical. The enemy fired on a timer, and the game had no idea what "on the beat" meant.

M4 gives the sandbox a sound track and a clock to go with it. A small drum loop plays on a real audio device, the music clock tells the simulation which beat is being heard right now, and the enemy's pattern is timed against that beat instead of against wall-clock seconds. The point is not to ship finished music. It is to make the rhythm real, so the next milestones can build on a clock that already agrees with the sound.

## One number for time crosses the thread boundary

The audio device runs on its own thread. The game runs on the main thread. They need to agree about time, but they do not need to share much.

The tempting design is to share a pair of values: "how many frames have been played" and "when did we read that?" That works until one side updates one value and not the other. The design I ended up with shares one number instead: the stream origin, the host time at which frame 0 of the output stream is heard.

```cpp
beats = (host_time - origin) * bpm / 60
```

At 174 BPM, an origin of 100.0 s means beat 0 is heard at 100.0 s, beat 2.9 is heard one second later, and so on. The audio thread computes that origin from the device's own position and stores it as an [atomic](https://en.cppreference.com/w/cpp/atomic/atomic) `double`. The main thread reads it and turns "now" into "which beat is playing now". No lock, no queue, no pair of values that can get out of step.

The origin is not the same thing as "when the buffer was submitted". A device may have hundreds of frames queued ahead of the speaker. [WASAPI](https://learn.microsoft.com/en-us/windows/win32/coreaudio/wasapi) exposes that as a playback position ([`GetPosition`](https://learn.microsoft.com/en-us/windows/win32/api/audioclient/nf-audioclient-iaudioclock-getposition)) plus a [QPC](https://learn.microsoft.com/en-us/windows/win32/sysinfo/acquiring-high-resolution-time-stamps) timestamp; [ALSA](https://www.alsa-project.org/alsa-doc/alsa-lib/pcm.html) exposes it as a delay ([`snd_pcm_delay`](https://www.alsa-project.org/alsa-doc/alsa-lib/group___p_c_m.html), frames written but not yet heard). In both cases the origin is derived from the moment sound is actually heard. The audio thread does the subtraction and publishes only that origin as one atomic `double` (`NaN` means "no reading yet"), so the main thread can never see a position from one update and a timestamp from another:

```cpp
// ALSA: read the delay, then read the clock right after it
if (snd_pcm_delay(pcm, &delay) == 0 && snd_pcm_state(pcm) == SND_PCM_STATE_RUNNING) {
    const double now    = cc::current_time_steady_secs();
    const std::int64_t played = written - delay;
    if (played > 0)
        m_Origin.store(now - double(played) / audio::k_sample_rate);
}
```

![The main thread and the audio thread side by side: the panel's volume crosses to Mixer::render as an atomic float, the origin crosses back to MusicClock::update as an atomic double (NaN until the first reading), and lost and underruns are read each frame; the audio thread waits for room, renders, hands the frames to the device and computes the origin](images/m4-threads.png)

The Windows path does the same with `position / frequency` and the QPC timestamp. Both backends skip bogus readings: WASAPI's early readings at position 0, and ALSA's non-`RUNNING` states. Until a real origin arrives, `stream_origin_secs()` stays empty.

## The audio thread owns its device

Both backends follow the same lifetime rules, even though the APIs are very different.

`AudioOutput::start` allocates an `Impl` on the heap, moves the render callback into it, starts a named `audio` thread, and then waits on a semaphore. The audio thread opens the device, stores the failing call and its error code if anything went wrong, releases the semaphore, and only then enters the real-time loop. If opening fails, `start` returns `cc::error` and the local `Impl` is destroyed before returning, which joins the thread. That means a machine with no audio device fails cleanly, and CI runners without sound can skip the audio test instead of hanging.

The device objects live on the audio thread's stack, not inside `Impl`. That matters most on Windows, where COM objects belong to the [apartment](https://learn.microsoft.com/en-us/windows/win32/com/processes--threads--and-apartments) that created them. Keeping [`IAudioClient`](https://learn.microsoft.com/en-us/windows/win32/api/audioclient/nn-audioclient-iaudioclient), the render client, the clock and the [MMCSS](https://learn.microsoft.com/en-us/windows/win32/procthread/multimedia-class-scheduler-service) handle as stack locals in `run()` means they are released on the same thread that created them, in reverse order, and [`CoUninitialize()`](https://learn.microsoft.com/en-us/windows/win32/api/combaseapi/nf-combaseapi-couninitialize) happens before the thread exits. Stopping is just as explicit: the destructor sets a stop flag, wakes the Windows wait handle (or lets ALSA's 200 ms wait time out), joins the thread, and only then tears the rest down.

The real-time loop has [the usual rules](http://www.rossbencina.com/code/real-time-audio-programming-101-time-waits-for-nothing): no locks, no heap allocation, no logging. It asks the device how much room it has and fills it: on Windows directly into WASAPI's buffer ([`GetCurrentPadding`](https://learn.microsoft.com/en-us/windows/win32/api/audioclient/nf-audioclient-iaudioclient-getcurrentpadding), [`GetBuffer`](https://learn.microsoft.com/en-us/windows/win32/api/audioclient/nf-audioclient-iaudiorenderclient-getbuffer), [`ReleaseBuffer`](https://learn.microsoft.com/en-us/windows/win32/api/audioclient/nf-audioclient-iaudiorenderclient-releasebuffer)), on ALSA through a 480-frame stack buffer (`snd_pcm_wait`, `snd_pcm_avail_update`, `snd_pcm_writei`). Then it updates the origin, from `GetPosition` or `snd_pcm_delay`.

ALSA has one extra trap. `snd_pcm_writei` is a blocking call in the mode I used, so the loop must never ask it to write more frames than are currently available. Writing only `min(pending, avail)` keeps the call from blocking on a stalled sink, which would turn "stop the audio thread" into a hang.

An [underrun](https://en.wikipedia.org/wiki/Buffer_underrun) has a clear meaning in this model. While the device has nothing to play, the stream position stops advancing but host time keeps moving, so the computed origin shifts later by the length of the gap. The clock follows it: the music really did pause, so beat 0 was heard later than before. A gap above 50 ms makes the clock jump; a smaller one is smoothed in.

![A model of two underruns, 30 ms and 80 ms: the music heard stands still while host time goes on; the device origin moves later by each gap, the music clock smooths in the 30 ms change and takes over the 80 ms one in a single update once it is more than 50 ms behind](images/m4-underrun.png)

## The mixer stays boring

The callback the audio thread calls is just a mixer:

```cpp
void Mixer::render(cc::span<float> out) {
    const float volume = m_Volume.load(cc::memory_order_relaxed);

    for (cc::isize i = 0; i < out.size(); i += k_channels) {
        if (m_Frame == m_NextStart) {        // advance to the next loop repeat
            ++m_Repeat;
            m_RepeatStart = m_NextStart;
            m_NextStart   = repeat_start(m_Repeat + 1, m_Loop.m_LengthFrames);
        }

        const float sample = cc::clamp(m_Loop.m_Samples[m_Frame - m_RepeatStart] * volume, -1.0f, 1.0f);

        for (int channel = 0; channel < k_channels; ++channel)
            out[i + channel] = sample;        // mono source -> stereo output

        ++m_Frame;
    }
}
```

It reads one mono drum loop, applies volume, clamps, and writes the same sample to both channels. The slightly subtle part is where a repeat starts.

The two-bar pattern at 174 BPM is 132,413.793 frames long, which is not a whole number. Rounding that length once and repeating it forever would drift by 0.21 frames per repeat, about 1 ms every 10 minutes, while the clock would still assume the exact musical length. Instead each repeat start is computed from the repeat number itself, never by adding to the previous start, and rounded to the nearest frame with [`std::llround`](https://en.cppreference.com/w/cpp/numeric/math/round):

```cpp
std::int64_t repeat_start(std::int64_t repeat, double length_frames) {
    return std::llround(static_cast<double>(repeat) * length_frames);
}
```

So the starts land 132,413 or 132,414 frames apart, but each one is at most half a frame off the grid, however long the game runs. The loop itself is synthesized up front, not loaded from a file. Kick, snare and hat are tiny wave recipes with exponential [envelopes](https://en.wikipedia.org/wiki/Envelope_(music)), generated into a `cc::vector<float>` once. The result is deterministic from a seed and cheap enough to regenerate. It is also a good test of the seam: if the loop length or the fade-out is wrong, you hear it every two bars.

![One hit of each synth voice at velocity 1: the kick, a sine falling from 150 to 50 Hz over 420 ms; the snare, a 180 Hz sine with noise rattle over 315 ms; the hat, the difference of two noise samples over 84 ms; each inside its exponential envelope](images/m4-voices.png)

![The shared envelope exp(−t / τ) for the kick (60 ms), snare (45 ms) and hat (12 ms): each reaches 37% after τ and is cut off at 7 τ with 0.09% left; the hat ends before the next 16th at 86.2 ms, while the snare and kick ring on under the following hits](images/m4-envelope.png)

![The drum loop's pattern over two bars of 16ths at 174 BPM: kick on steps 0 and 10, snare on 4 and 12, hat on every even step; one cell is 86.2 ms, and the loop is 2.76 s or 132,413.79 frames at 48 kHz](images/m4-drum-pattern.png)

## A clock that can be corrected gently

The music clock owns the mapping from host time to beats. It starts with an origin, converts time to beats, and can be nudged by the device.

```cpp
void MusicClock::update(double stream_origin_secs, double elapsed_secs) {
    m_ErrorSecs = stream_origin_secs - m_OriginSecs;

    if (std::abs(m_ErrorSecs) > k_max_error_secs)
        m_OriginSecs = stream_origin_secs;  // a big jump: follow it
    else
        m_OriginSecs += m_ErrorSecs * (1.0 - std::exp(-elapsed_secs / k_smoothing_secs));
}
```

Small differences are smoothing, not jumps. The device origin jitters a little from reading to reading, and the audio device clock and the system clock are [not the same clock](https://en.wikipedia.org/wiki/Clock_drift). A hard correction would make the beat grid twitch. A fixed blend per frame would depend on frame rate. The [exponential blend](https://en.wikipedia.org/wiki/Exponential_smoothing) uses elapsed time, so it behaves the same at 30 fps and 240 fps.

There is also an offset, in seconds, applied when asking for a beat:

```cpp
return (host_secs - m_OffsetSecs - m_OriginSecs) * m_Tempo.m_BeatsPerMinute / 60.0;
```

A positive offset means the sound arrives later than reported. That moves the beat later, which means firing pauses briefly when the slider goes up. It is the knob for the uncomfortable truth that "the device reported it" and "I heard it" are not always the same moment.

The clock also has a quiet fallback. If there is no audio device, or the device is lost after it started, `main` simply stops calling `update()`. The clock keeps its last origin and carries on in system time. No jump, no special "silent mode" clock, just the same object with no new corrections.

## The game reads beats, not samples

The wiring in `main.cpp` is deliberately ordered:

```cpp
auto drum_loop = generate_drum_loop(seed, k_tempo, cc::span<const DrumBar>(bars));
Mixer mixer(std::move(drum_loop));                 // immovable (atomic)

cc::optional<AudioOutput> output;
if (auto started = AudioOutput::start([&mixer](cc::span<float> out) { mixer.render(out); });
    started.has_value())
    output = std::move(started.value());
else
    CC_LOG_WARNING("No audio output, the game runs on system time: {}", started.error());

double     previous = cc::current_time_steady_secs();
MusicClock music_clock(k_tempo, previous);
```

The order matters because C++ destroys locals in reverse order. `output` is destroyed before `mixer`, so the audio thread is joined before the object it calls into disappears. That covers the normal exit and the early `return 0` for `--exit-after-steps`, which the `game_runs` test uses.

Every frame, before the simulation steps, the main thread applies the panel's volume and offset, then updates the clock from the device:

```cpp
mixer.set_volume(audio_panel.m_Volume);
music_clock.set_offset_secs(audio_panel.m_OffsetMs / 1000.0);

if (output.has_value()) {
    if (output.value().lost()) { /* warn once, fall back */ }
    else if (const auto origin = output.value().stream_origin_secs(); origin.has_value()) {
        music_clock.update(origin.value(), now - previous);
        audio_panel.m_DeviceClock = true;
    }
}
```

The `lost()` check comes first because a lost device may still have a last origin. Feeding that old origin back into the clock would freeze the beat grid in place.

The simulation side barely changes. Each [fixed step](https://gafferongames.com/post/fix_your_timestep/) already computes its own end time; it now asks the music clock for the beat at that moment:

```cpp
sandbox.step(actions, ray, music_clock.beats_at(step_end), k_sim_step_secs);
```

That is why the clock exposes `beats_at(time)` instead of a `now()`. A frame can run several fixed steps, and each one needs the beat at its own step end. Consecutive steps end exactly one step apart, even across frames, so the 16th-note grid lines up across frame boundaries instead of landing on "whenever a frame happened to run". In a model of 0.4 s of jittery 60 Hz frames, rings fire within 6.7 ms of their 16th when each step uses its own end time, and up to 19.7 ms late when every step uses `now`.

![Top: one frame with three steps at alpha 0.4, each asking for the beats at its own end time, the last one alpha steps before now. Bottom: 0.4 s of frames at about 60 Hz against the 16th grid at 174 BPM, with the step that fires each ring marked, once with each step at its own end and once with every step at now](images/m4-steps-on-grid.png)

The sandbox uses that beat to decide when to fire. `fire_rings` looks for grid lines the step crossed (`floor(beats * rings_per_beat)` moved up). A ring lands on every 16th note, with a bigger accent on whole beats. Two small guards keep that from misbehaving: if the clock steps back by less than a beat (a smoothing correction, or an offset change), the old beat is kept so a line does not fire twice; and a step fires at most one ring, so a long stall after a window drag skips the burst and resumes on the beat. The drawn enemy gets a small pulse on the beat too:

```cpp
float beat_pulse(double beats) {
    if (beats < 0.0)
        return 0.0f;

    const double t = 1.0 - (beats - std::floor(beats));
    return static_cast<float>(t * t * t * t);
}
```

The `beats < 0` case matters because the sandbox's beat counter is -1 until the first simulation step stores a beat. Without that guard, the pulse would start fully on. The pulse only changes the enemy's drawn radius; the hit sphere in the simulation stays the same size.

## What the measurements said

The Windows backend landed first. On a built-in 48 kHz stereo endpoint, WASAPI gave a 1,056-frame buffer, a clock frequency of 384,000 bytes/s, and an origin about 19 ms before `now` right after it arrived. The origin spread over two seconds was 0.51 to 0.79 ms across runs, well inside the 50 ms assertion budget but much noisier than the 0.05 ms I had seen in an earlier throwaway. The good news is that the noise looks like per-reading jitter, not drift, and the music clock's smoothing eats it.

The ALSA backend came next. On my WSL setup there was no playback device at all (`/dev/snd` had no PCM device and `default` could not be opened), so the real audio test there correctly returned 77 and CTest reported it as skipped. The useful work in WSL was the failure path: failed open, no leaks under ASan/LSan, clean teardown, and a temporary `null` PCM run to prove the render loop, stop flag and rapid start/join cycles all behaved. `null` was also a good reminder that not every backend can answer every question: it never enters a running state, so it cannot produce a meaningful origin spread.

On the Omarchy machine, with `default` reaching [PipeWire](https://pipewire.org/) over ALSA, the real test passed. The origin spread over 2 s was 0.125 ms in the first run and 0.022 to 0.032 ms in five repeats on `linux-clang`, and 0.021 to 0.119 ms in five `linux-clang-asan` runs. Underruns stayed at 0. That is tighter than Windows on this hardware and far inside the 50 ms budget. It still does not prove end-to-end latency is zero; the only honest check for that is listening and nudging the offset.

The Linux runs also exposed a leak that was not mine. Opening ALSA's `default` device through PipeWire's plugin leaked about 21 KB per open, even in a tiny C program with no Vespera code and with `snd_config_update_free_global()` called after close. The same program leaked nothing with ALSA's `null` device. Freeing ALSA's global config turned out to be the problem, not the fix: it also unloaded the PipeWire libraries before [LeakSanitizer](https://github.com/google/sanitizers/wiki/AddressSanitizerLeakSanitizer)'s report at exit, so the leaked frames had no library name and no suppression could match them. Without the call, `leak:libpipewire-0.3.so` in `tests/lsan.supp` matches the remaining few KB, and both the audio test and `game_runs` keep leak detection on. The CI runners have no audio device, so `platform_test_audio_output` is skipped there (exit 77) on all three lanes.

## Where M4 ends

At the end of M4, `vespera` can open a real output device on Windows and Linux, play a looping drum pattern, and drive the sandbox from a beat clock derived from the device's own playback position. When there is no device, or the device disappears, the game keeps running on system time and logs the problem instead of crashing or freezing.

The hand checks on Windows and Omarchy both passed: the loop played without clicks, the pulse and the rings sat on the beat at offset 0 ms, the offset slider moved them, volume worked, and a lost or missing device fell back to system time. On Windows the device was the built-in Realtek output (Speakers, Realtek(R) Audio Codec with THX Spatial Audio). On Omarchy it was the Radeon High Definition Audio Controller through PipeWire. Both settled at 0 ms offset.

There is also a small Music panel now: volume, offset, a beat marker that pulses with `beat_pulse`, the bar and beat number, whether the clock is following the device or running on system time, the clock error, and the underrun count. The panel only edits the values; `main` applies them and fills in the readings.

The gamepad check I still owe from M3 is still open. The only controllers I had nearby were Steam Controllers, which the current XInput/evdev path does not pick up. The real target for that check is the Steam Frame's controllers.

The next step is [M5](000-why-build-an-engine.md#vespera-roadmap): put the same slice into VR, with OpenXR, view-instanced rendering, and controls mapped onto the Steam Frame.
