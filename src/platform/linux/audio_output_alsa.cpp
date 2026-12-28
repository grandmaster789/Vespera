#include "../platform.h"

#if VESPERA_PLATFORM == VESPERA_PLATFORM_LINUX

#include <alsa/asoundlib.h>
#include <pthread.h>
#include <sched.h>

#include <cerrno>
#include <cmath>
#include <cstdint>
#include <limits>
#include <semaphore>

#include "../audio_output.h"
#include "audio/audio_format.h"

#include <clean-core/common/time.hh>
#include <clean-core/string/format.hh>
#include <clean-core/thread/atomic.hh>
#include <clean-core/thread/native_thread.hh>

#include <algorithm>

namespace vespera::platform {
    namespace {
        // owned by the audio thread's stack; released in reverse order on every exit path
        struct Device {
            snd_pcm_t* m_Pcm    = nullptr;
            bool       m_Opened = false; // set once open succeeded: the stop path drops the stream before closing

            ~Device() {
                if (m_Pcm) {
                    if (m_Opened) (void)snd_pcm_drop(m_Pcm);
                    (void)snd_pcm_close(m_Pcm);
                }
                // ALSA keeps parsed config in a global cache that LeakSanitizer can report: free it on
                // both the close path and the failed-open path (CI's ASan lane has no audio device)
                snd_config_update_free_global();
            }
        };
    }

    // holds only what both threads touch (same cross-thread shape as the Windows backend)
    struct AudioOutput::Impl {
        AudioRender           m_Render;
        cc::native_thread     m_Thread;

        std::binary_semaphore m_Ready{0};
        int                   m_OpenError = 0; // plain: written before release(), read after acquire(); ALSA negative errno
        const char*           m_FailedCall = nullptr;

        cc::atomic<bool>      m_Stop{false};
        cc::atomic<bool>      m_Lost{false};
        cc::atomic<int>       m_Underruns{0};
        cc::atomic<double>    m_Origin{std::numeric_limits<double>::quiet_NaN()};

        void run();

        ~Impl();
    };

    void AudioOutput::Impl::run() {
        Device d;

        auto fail = [&](const char* call, int err) {
            m_FailedCall = call;
            m_OpenError  = err;
            m_Ready.release();
        };

        // open "default" for playback; CI with no sound device fails here
        int err = snd_pcm_open(&d.m_Pcm, "default", SND_PCM_STREAM_PLAYBACK, 0);
        if (err < 0) {
            d.m_Pcm = nullptr; // a failed snd_pcm_open hands back nothing we may pass to snd_pcm_close
            fail("snd_pcm_open", err);
            return;
        }

        err = snd_pcm_set_params(
            d.m_Pcm,
            SND_PCM_FORMAT_FLOAT_LE,
            SND_PCM_ACCESS_RW_INTERLEAVED,
            audio::k_channels,
            audio::k_sample_rate,
            1,      // soft resampling: ALSA converts if the device runs at another rate
            40'000  // latency in microseconds
        );
        if (err < 0) {
            fail("snd_pcm_set_params", err); // ~Device closes m_Pcm before ~Impl's join returns
            return;
        }

        // real-time priority, best effort: normal users are usually refused, which is fine
        sched_param param { .sched_priority = sched_get_priority_min(SCHED_FIFO) + 10 };
        (void)pthread_setschedparam(pthread_self(), SCHED_FIFO, &param);

        // no prefill: the stream starts itself once its buffer fills, and until then snd_pcm_wait returns at once
        d.m_Opened = true;
        m_Ready.release();

        // --- real-time loop: stack buffer only, no allocation ---
        float        buffer[480 * audio::k_channels];
        std::int64_t written = 0;               // frames written since open: needed for the origin
        int          pending = 0, offset = 0;   // frames rendered but not yet written

        // returns false when recovery failed and the stream is lost
        auto recover = [&](int e) -> bool {
            if (e == -EPIPE) m_Underruns.fetch_add(1);
            if (snd_pcm_recover(d.m_Pcm, e, 1) < 0) { // 1 = silent: don't print
                m_Lost.store(true);
                return false;
            }
            return true;
        };

        while (true) {
            // 1. wait (0 = timeout, 1 = room, < 0 = error), then check the stop flag
            err = snd_pcm_wait(d.m_Pcm, 200);
            if (m_Stop.load()) break;
            if (err < 0) {
                if (!recover(err)) break;
                continue; // pending frames stay pending and go out on the next pass
            }

            // 2. frames we may write without blocking
            const snd_pcm_sframes_t avail = snd_pcm_avail_update(d.m_Pcm);
            if (avail < 0) {
                if (!recover(static_cast<int>(avail))) break;
                continue;
            }

            // 3. render only when nothing older is still waiting to go out
            if (pending == 0 && avail > 0) {
                const int n = static_cast<int>(std::min<snd_pcm_sframes_t>(avail, 480));
                m_Render(cc::span<float>(buffer, static_cast<cc::isize>(n) * audio::k_channels));
                pending = n;
                offset  = 0;
            }

            // 4. write at most what fits (never block writei on a stalled sink, or join() hangs on shutdown)
            const int to_write = static_cast<int>(std::min<snd_pcm_sframes_t>(pending, avail));
            if (to_write > 0) {
                const snd_pcm_sframes_t w = snd_pcm_writei(d.m_Pcm, buffer + offset * audio::k_channels, to_write);
                if (w < 0) {
                    if (!recover(static_cast<int>(w))) break;
                    continue;
                }
                written += w;
                offset  += static_cast<int>(w);
                pending -= static_cast<int>(w);
            }

            // 5. origin: delay is frames written but not yet heard, so written - delay is heard now
            snd_pcm_sframes_t delay = 0;
            if (snd_pcm_delay(d.m_Pcm, &delay) == 0 && snd_pcm_state(d.m_Pcm) == SND_PCM_STATE_RUNNING) {
                const double now = cc::current_time_steady_secs(); // right after delay
                const std::int64_t played = written - static_cast<std::int64_t>(delay);
                if (played > 0)
                    m_Origin.store(now - static_cast<double>(played) / audio::k_sample_rate);
            }
        }

        // ~Device drops and closes the device before the thread exits
    }

    AudioOutput::Impl::~Impl() {
        m_Stop.store(true);
        if (m_Thread.joinable()) m_Thread.join(); // the thread notices within 200 ms (snd_pcm_wait timeout)
    }

    cc::result<AudioOutput> AudioOutput::start(AudioRender render) {
        auto impl = cc::make_unique<Impl>();
        impl->m_Render = std::move(render);

        impl->m_Thread = cc::native_thread::start([p = impl.get()] { p->run(); }, { .name = "audio" });
        impl->m_Ready.acquire();

        if (impl->m_OpenError < 0)
            return cc::error(cc::format(
                "audio: {} failed: {} ({})",
                impl->m_FailedCall,
                snd_strerror(impl->m_OpenError),
                impl->m_OpenError
            )); // ~Impl joins the thread before the error returns

        return AudioOutput(std::move(impl));
    }

    AudioOutput::~AudioOutput() = default;
    AudioOutput::AudioOutput(AudioOutput&&) noexcept = default;
    AudioOutput& AudioOutput::operator = (AudioOutput&&) noexcept = default;

    AudioOutput::AudioOutput(cc::unique_ptr<Impl>&& impl):
        m_Impl(std::move(impl))
    {
    }

    cc::optional<double> AudioOutput::stream_origin_secs() const {
        auto origin = m_Impl->m_Origin.load();
        if (std::isnan(origin))
            return {};
        return origin;
    }

    bool AudioOutput::lost() const {
        return m_Impl->m_Lost.load();
    }

    int AudioOutput::underruns() const {
        return m_Impl->m_Underruns.load();
    }
}

#endif
