#include "../platform.h"

#if VESPERA_PLATFORM == VESPERA_PLATFORM_WINDOWS

//
// WASAPI audio output device
// https://learn.microsoft.com/en-us/windows/win32/coreaudio/rendering-a-stream

#include "platform_windows.h" // make sure the NO... macros are defined
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <mmreg.h>
#include <avrt.h>

#undef small // rpcndr.h (via mmdeviceapi.h) defines `#define small char`, which breaks cc::string's `small` member

#include <semaphore>

#include "../audio_output.h"
#include "audio/audio_format.h"
#include "platform/platform_error.h"

#include <clean-core/thread/atomic.hh>
#include <clean-core/thread/native_thread.hh>
#include <clean-core/string/format.hh>

#include <cmath>
#include <limits>

namespace vespera::platform {
    namespace {
        // COM objects and MMCSS handle owned by the audio thread's stack; released in reverse order
        struct Device {
            bool                 m_ComInitialized = false;
            IMMDeviceEnumerator* m_Enumerator     = nullptr;
            IMMDevice*           m_Device         = nullptr;
            IAudioClient*        m_Client         = nullptr;
            IAudioRenderClient*  m_RenderClient   = nullptr;
            IAudioClock*         m_Clock          = nullptr;
            HANDLE               m_MmcssTask      = nullptr;

            ~Device() {
                if (m_MmcssTask)
                    AvRevertMmThreadCharacteristics(m_MmcssTask);
                if (m_Clock)
                    m_Clock->Release();
                if (m_RenderClient)
                    m_RenderClient->Release();
                if (m_Client)
                    m_Client->Release();
                if (m_Device)
                    m_Device->Release();
                if (m_Enumerator)
                    m_Enumerator->Release();
                if (m_ComInitialized)
                    CoUninitialize();
            }
        };
    }

    // holds only what both threads touch
    struct AudioOutput::Impl {
        AudioRender           m_Render;
        HANDLE                m_Event = nullptr;
        cc::native_thread     m_Thread; // default-constructible; started in start()

        std::binary_semaphore m_Ready { 0 };
        HRESULT               m_OpenResult = S_OK; // plain: written before m_Ready.release(), read after acquire()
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

        auto fail = [&](const char* call, HRESULT hr) {
            m_FailedCall  = call;
            m_OpenResult  = hr;
            m_Ready.release();
        };

        // 1. COM on this thread (S_OK and S_FALSE are both success)
        HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (FAILED(hr)) {
            fail("CoInitializeEx", hr);
            return;
        }
        d.m_ComInitialized = true;

        // 2. enumerator
        hr = CoCreateInstance(
            __uuidof(MMDeviceEnumerator),
            nullptr,
            CLSCTX_ALL,
            __uuidof(IMMDeviceEnumerator),
            reinterpret_cast<void**>(&d.m_Enumerator)
        );
        if (FAILED(hr)) {
            fail("CoCreateInstance", hr);
            return;
        }

        // 3. default render endpoint (fails on machines with no output device)
        hr = d.m_Enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &d.m_Device);
        if (FAILED(hr)) {
            fail("GetDefaultAudioEndpoint", hr);
            return;
        }

        // 4. audio client
        hr = d.m_Device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&d.m_Client));
        if (FAILED(hr)) {
            fail("Activate", hr);
            return;
        }

        // 5. initialize shared-mode float32 stream with event-driven callbacks
        WAVEFORMATEX format = {
            .wFormatTag      = static_cast<WORD>(WAVE_FORMAT_IEEE_FLOAT),
            .nChannels       = static_cast<WORD>(audio::k_channels),
            .nSamplesPerSec  = static_cast<DWORD>(audio::k_sample_rate),
            .nAvgBytesPerSec = static_cast<DWORD>(audio::k_sample_rate * audio::k_channels * static_cast<int>(sizeof(float))),
            .nBlockAlign     = static_cast<WORD>(audio::k_channels * static_cast<int>(sizeof(float))),
            .wBitsPerSample  = 32,
            .cbSize          = 0
        };

        hr = d.m_Client->Initialize(
            AUDCLNT_SHAREMODE_SHARED,
            AUDCLNT_STREAMFLAGS_EVENTCALLBACK |
            AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
            AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
            0,
            0,
            &format,
            nullptr
        );
        if (FAILED(hr)) {
            fail("Initialize", hr);
            return;
        }

        // 6. event handle (created by start so ~Impl owns its lifetime)
        hr = d.m_Client->SetEventHandle(m_Event);
        if (FAILED(hr)) {
            fail("SetEventHandle", hr);
            return;
        }

        // 7. buffer size
        UINT32 buffer_frames = 0;
        hr = d.m_Client->GetBufferSize(&buffer_frames);
        if (FAILED(hr)) {
            fail("GetBufferSize", hr);
            return;
        }

        // 8. render client, audio clock and clock frequency (in bytes per second)
        hr = d.m_Client->GetService(__uuidof(IAudioRenderClient), reinterpret_cast<void**>(&d.m_RenderClient));
        if (FAILED(hr)) {
            fail("GetService(IAudioRenderClient)", hr);
            return;
        }

        hr = d.m_Client->GetService(__uuidof(IAudioClock), reinterpret_cast<void**>(&d.m_Clock));
        if (FAILED(hr)) {
            fail("GetService(IAudioClock)", hr);
            return;
        }

        UINT64 frequency = 0;
        hr = d.m_Clock->GetFrequency(&frequency);
        if (FAILED(hr)) {
            fail("GetFrequency", hr);
            return;
        }

        // 9. MMCSS priority (best effort: carry on if null)
        DWORD task_index = 0;
        d.m_MmcssTask = AvSetMmThreadCharacteristicsW(L"Pro Audio", &task_index);

        // 10. prefill the whole buffer before starting
        BYTE* data = nullptr;
        hr = d.m_RenderClient->GetBuffer(buffer_frames, &data);
        if (FAILED(hr)) {
            fail("GetBuffer", hr);
            return;
        }

        m_Render(cc::span<float>(
            reinterpret_cast<float*>(data),
            static_cast<cc::isize>(buffer_frames) * audio::k_channels
        ));

        hr = d.m_RenderClient->ReleaseBuffer(buffer_frames, 0);
        if (FAILED(hr)) {
            fail("ReleaseBuffer", hr);
            return;
        }

        // 11. start
        hr = d.m_Client->Start();
        if (FAILED(hr)) {
            fail("Start", hr);
            return;
        }

        // 12. opened successfully
        m_Ready.release();

        // --- real-time loop: no locking, no allocating, no logging ---
        bool in_gap = false;
        while (true) {
            WaitForSingleObject(m_Event, 200);
            if (m_Stop.load()) break;

            UINT32 padding = 0;
            if (FAILED(d.m_Client->GetCurrentPadding(&padding))) {
                m_Lost.store(true);
                break;
            }

            if (padding == 0) {
                if (!in_gap) {
                    m_Underruns.fetch_add(1);
                    in_gap = true;
                }
            }
            else {
                in_gap = false;
            }

            const UINT32 n = buffer_frames - padding;
            if (n > 0) {
                BYTE* data = nullptr;
                if (FAILED(d.m_RenderClient->GetBuffer(n, &data))) {
                    m_Lost.store(true);
                    break;
                }
                m_Render(cc::span<float>(
                    reinterpret_cast<float*>(data),
                    static_cast<cc::isize>(n) * audio::k_channels
                ));
                if (FAILED(d.m_RenderClient->ReleaseBuffer(n, 0))) {
                    m_Lost.store(true);
                    break;
                }
            }

            UINT64 position = 0, qpc = 0;
            if (FAILED(d.m_Clock->GetPosition(&position, &qpc))) {
                m_Lost.store(true);
                break;
            }
            // position is in bytes and frequency is bytes per second; skip the initial position-0 readings
            if (position != 0)
                m_Origin.store(double(qpc) * 1e-7 - double(position) / double(frequency));
        }

        (void)d.m_Client->Stop();
    }

    AudioOutput::Impl::~Impl() {
        m_Stop.store(true);

        if (m_Event)
            SetEvent(m_Event); // wake it now instead of waiting for the 200 ms timeout

        if (m_Thread.joinable())
            m_Thread.join();

        if (m_Event)
            CloseHandle(m_Event); // only after the join: the thread may still be waiting on it
    }

    cc::result<AudioOutput> AudioOutput::start(AudioRender render) {
        auto impl = cc::make_unique<Impl>();
        impl->m_Render = std::move(render);
        impl->m_Event  = CreateEventW(nullptr, FALSE, FALSE, nullptr); // auto-reset

        if (!impl->m_Event)
            return cc::error(last_os_error_message());

        impl->m_Thread = cc::native_thread::start([p = impl.get()] { p->run(); }, { .name = "audio" });
        impl->m_Ready.acquire();

        if (FAILED(impl->m_OpenResult))
            return cc::error(cc::format(
                "audio: {} failed (0x{:08x})",
                impl->m_FailedCall,
                static_cast<unsigned long>(impl->m_OpenResult)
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
