#include "core/engine.h"
#include "core/fixed_step.h"
#include "platform/window.h"
#include "platform/gamepad.h"
#include "input/input.h"
#include "input/actions.h"
#include "gen/city.h"
#include "gen/corridor.h"
#include "gen/drum_loop.h"
#include "gen/terrain.h"
#include "render/renderer.h"
#include "render/render_packet.h"
#include "vespera/sandbox.h"
#include "vespera/sandbox_view.h"
#include "ui/imgui_platform.h"
#include "audio/mixer.h"
#include "audio/music_clock.h"
#include "platform/audio_output.h"

#include <clean-core/record/log.hh>
#include <clean-core/record/domain.hh>
#include <clean-core/common/time.hh>
#include <clean-core/error/optional.hh>
#include <clean-core/error/result.hh>
#include <clean-core/platform/environment.hh>
#include <clean-core/string/from_string.hh>
#include <clean-core/string/string_view.hh>
#include <clean-core/thread/thread.hh>
#include <clean-core/thread/async_thread_pool.hh>

#include <shaped-graphics/backends/vulkan/vulkan_context.hh>

#include <imgui/imgui.h>

#include <clean-core/container/fixed_array.hh>

#include <algorithm>
#include <cstdint>

constexpr float k_sim_step_secs = 1.0f / 120.0f; // aim for 120 fps
constexpr int   k_exit_no_gpu   = 77;

#ifdef CC_DEBUG
    constexpr bool k_validation = true;
#else
    constexpr bool k_validation = false; // Release and RelWithDebInfo builds
#endif

namespace {
    using vespera::render::LineVertex;
    using vespera::rail::Rail;
    using vespera::gen::DrumBar;

    // closed loop of about 3km
    // neighboring points are 200-350m apart and differ at most 25m in height (keep slope steepness in mind)
    const tg::pos3f k_rail_points[] = {
        tg::pos3f(   0, 30, -500),
        tg::pos3f( 300, 35, -450),
        tg::pos3f( 550, 45, -250),
        tg::pos3f( 600, 60,    0),
        tg::pos3f( 500, 70,  250),
        tg::pos3f( 250, 55,  420),
        tg::pos3f(   0, 40,  380),
        tg::pos3f(-200, 30,  450),
        tg::pos3f(-450, 35,  300),
        tg::pos3f(-550, 40,    0),
        tg::pos3f(-450, 30, -300),
        tg::pos3f(-250, 25, -480)
    };

    constexpr float k_landscape_margin = 400.0f; // meters of landscape around the rail's extent
    constexpr float k_corridor_radius  =  30.0f; // must be wider than the play field's half width (currently 12m)

    // bullet speed of 21.75 m/s is tuned to 174 BPM, so the loop and the clock must share this tempo explicitly
    constexpr vespera::audio::Tempo k_tempo { 174.0 };

    //         0  1  2  3  4  5  6  7  8  9 10 11 12 13 14 15
    // kick    x                             x
    // snare               x                       x
    // hat     x     x     x     x     x     x     x     x
    cc::fixed_array<DrumBar, 2> make_drum_bars() {
        DrumBar bar;

        bar.m_Kick[0]   = 1.0f;
        bar.m_Kick[10]  = 1.0f;
        bar.m_Snare[4]  = 1.0f;
        bar.m_Snare[12] = 1.0f;

        for (int step = 0; step < vespera::gen::k_bar_subdivision; step += 2)
            bar.m_Hat[step] = 1.0f;

        return { bar, bar };
    }

    // generated once - terrain and city around the rail
    cc::vector<LineVertex> generate_landscape(const Rail& rail) {
        using Corridor      = vespera::gen::Corridor;
        using TerrainParams = vespera::gen::TerrainParams;
        using CityParams    = vespera::gen::CityParams;

        tg::pos2f min_extent( 1e9f,  1e9f);
        tg::pos2f max_extent(-1e9f, -1e9f);

        for (const auto& pt: k_rail_points) {
            min_extent = tg::pos2f(std::min(min_extent[0], pt[0]), std::min(min_extent[1], pt[2]));
            max_extent = tg::pos2f(std::max(max_extent[0], pt[0]), std::max(max_extent[1], pt[2]));
        }

        min_extent = tg::pos2f(min_extent[0] - k_landscape_margin, min_extent[1] - k_landscape_margin);
        max_extent = tg::pos2f(max_extent[0] + k_landscape_margin, max_extent[1] + k_landscape_margin);

        const Corridor corridor(rail, k_corridor_radius);

        const TerrainParams terrain_params = {
            .m_Seed          = 3,
            .m_Min           = min_extent,
            .m_Max           = max_extent,
            .m_CellsPerSide  = 128,
            .m_Amplitude     = 35.0f,
            .m_Wavelength    = 400.0f,
            .m_Octaves       = 5,
            .m_RailClearance = 12.0f, // below the play field's half height (currently 7m) with some room to spare
            .m_Color         = tg::vec4f(0.15f, 0.45f, 0.3f, 1.0f)
        };

        const CityParams city_params = {
            .m_Seed        = 3,
            .m_Min         = min_extent,
            .m_Max         = max_extent,
            .m_BlockSize   = 40.0f,
            .m_StreetWidth = 20.0f,
            .m_MinHeight   = 10.0f,
            .m_MaxHeight   = 50.0f,
            .m_MaxSlope    = 0.3f,
            .m_Color       = tg::vec4f(0.3f, 0.6f, 0.9f, 1.0f)
        };

        auto generated = vespera::gen::generate_terrain(terrain_params, corridor);
        auto buildings = vespera::gen::generate_city(city_params, terrain_params, corridor);

        generated.push_back_range(cc::span<const LineVertex>(buildings));

        return generated;
    }
}

cc::result<cc::optional<int>> parse_arg_exit_after_steps(
    int argc,
    char* argv[],
    int i
) {
    if (argv[i] != cc::string_view("--exit-after-steps"))
        return cc::optional<int>{}; // not our flag, indicate success with no value

    if (i + 1 >= argc)
        return cc::error("Missing argument for --exit-after-steps");

    auto num_steps = cc::from_string<int>(argv[i + 1]);
    if (!num_steps.has_value())
        return cc::error(cc::format("--exit-after-steps failed to parse '{}'", argv[i + 1]));

    return num_steps;
}

int main(int argc, char* argv[]) {
    using vespera::core::Engine;
    using vespera::core::FixedStep;
    using vespera::platform::WindowDesc;
    using vespera::platform::Window;
    using vespera::platform::Gamepad;
    using vespera::input::InputState;
    using vespera::input::e_Key;
    using vespera::input::ActionMapper;
    using vespera::input::CaptureState;
    using vespera::render::Renderer;
    using vespera::render::LineVertex;
    using vespera::ui::ImGuiPlatform;
    using vespera::game::Sandbox;
    using vespera::game::SandboxView;
    using vespera::game::ChaseCamera;
    using vespera::game::AudioPanel;
    using vespera::audio::Mixer;
    using vespera::audio::MusicClock;
    using vespera::platform::AudioOutput;
    using vespera::audio::step_end_secs;

    Engine engine;

    const cc::scoped_async_homes homes; // use default settings (auto-assign compute_workers, no io_workers, don't linger)

    cc::rec::g_default_domain.set_enabled(cc::rec::level::debug, true); // enable debug logging for the default domain

    cc::optional<int> exit_after_steps;

    CC_LOG_INFO("Vespera {}", VESPERA_VERSION);

    // NOTE not super clean, but this will work while we only have a single
    //      commandline flag with a positional argument directly after it
    for (int i = 0; i < argc; ++i) {
        if (!exit_after_steps.has_value()) {
            auto parse_result = parse_arg_exit_after_steps(argc, argv, i);

            if (parse_result.has_error()) {
                CC_LOG_ERROR("{}", parse_result.error());
                return 2;
            }

            exit_after_steps = parse_result.value();
        }
    }

    // read from the environment
    const auto require_gpu = cc::environment_variable("VESPERA_REQUIRE_GPU");
    const int exit_no_gpu =
        require_gpu.has_value() &&
        require_gpu.value() == "1" ?
        1 :
        k_exit_no_gpu;

    WindowDesc desc;
    auto window_create_result = Window::create(desc);
    InputState input;
    Gamepad    gamepad;
    FixedStep  stepper(k_sim_step_secs);

    if (!window_create_result.has_value()) {
        CC_LOG_ERROR("Failed to create window: {}", window_create_result.error());
        return 1;
    }

    auto window = std::move(window_create_result.value());

    auto client_size = window.client_size();
    CC_LOG_INFO("Window created: {}x{}", client_size[0], client_size[1]);

    sg::backend::vulkan::vulkan_config vk_config;
    vk_config.enable_validation_layers = k_validation;

    auto ctx_result = sg::create_vulkan_context(vk_config);

    if (!ctx_result.has_value()) {
        CC_LOG_ERROR("Failed to create vulkan context: {}", ctx_result.error());
        return exit_no_gpu; // bit of an assumption here, but probable
    }

    auto ctx = std::move(ctx_result.value());

    ImGuiPlatform imgui;

#ifdef CC_DEBUG
    // ? set_message_callback

#endif

    auto renderer_result = Renderer::create(ctx, window);
    if (!renderer_result.has_value()) {
        CC_LOG_ERROR("Failed to create Renderer: {}", renderer_result.error());
        return 1;
    }
    auto renderer = std::move(renderer_result.value());

    auto sandbox_result = Sandbox::create(cc::span<const tg::pos3f>(k_rail_points));
    if (!sandbox_result.has_value()) {
        CC_LOG_ERROR("Failed to create sandbox: {}", sandbox_result.error());
        return 1;
    }
    auto sandbox = std::move(sandbox_result.value());

    {
        const auto background = generate_landscape(sandbox.rail());
        renderer.set_static_lines(cc::span<const LineVertex>(background));
        CC_LOG_INFO("Background: {} line segments, rail {:.0f}m", background.size() / 2, sandbox.rail().length());
    }

    ActionMapper mapper;
    SandboxView  view(k_sim_step_secs);
    ChaseCamera  camera;

    constexpr std::uint64_t seed = 3;
    const auto              bars = make_drum_bars();

    auto drum_loop = vespera::gen::generate_drum_loop(seed, k_tempo, cc::span<const DrumBar>(bars));
    Mixer mixer(std::move(drum_loop)); // immovable (atomic); the callback refers to it

    // declared after mixer, so reverse destruction joins the audio thread before mixer is destroyed on every exit
    cc::optional<AudioOutput> output;
    if (auto started = AudioOutput::start([&mixer](cc::span<float> out) { mixer.render(out); });
        started.has_value())
        output = std::move(started.value());
    else
        CC_LOG_WARNING("No audio output, the game runs on system time: {}", started.error());

    double     previous = cc::current_time_steady_secs(); // after open, so opening time isn't in the first frame's dt
    MusicClock music_clock(k_tempo, previous);             // no longer const: update() and set_offset_secs()
    AudioPanel audio_panel;
    bool       reported_lost = false;

    while (!window.close_requested()) {
        double now = cc::current_time_steady_secs();

        window.poll_events(input);
        gamepad.poll(input.m_Gamepad, now);

        int num_steps = stepper.advance(now - previous);

        mixer.set_volume(audio_panel.m_Volume);
        music_clock.set_offset_secs(audio_panel.m_OffsetMs / 1000.0);

        audio_panel.m_DeviceClock = false;
        if (output.has_value()) {
            if (output.value().lost()) {
                if (!reported_lost) {
                    CC_LOG_WARNING("Audio output lost, continuing on system time");
                    reported_lost = true;
                }
            }
            else if (const auto origin = output.value().stream_origin_secs(); origin.has_value()) {
                music_clock.update(origin.value(), now - previous);
                audio_panel.m_DeviceClock = true;
            }
            audio_panel.m_Underruns = output.value().underruns();
        }
        audio_panel.m_ClockErrorMs = music_clock.error_secs() * 1000.0;

        // simulation steps
        for (int i = 0; i < num_steps; ++i) {
            const CaptureState capture {
                imgui.wants_mouse(),
                imgui.wants_keyboard()
            };

            if (input.m_Keyboard[e_Key::escape].m_Pressed &&
                !capture.m_Keyboard // not while typing in a textfield
            )
                window.close();

            const auto actions = mapper.map(input, capture);
            const auto ray     = view.cursor_ray_in_play_field(actions.m_AimCursor, window.client_size());

            const double step_end = step_end_secs(
                now,
                stepper.alpha(),
                i,
                num_steps,
                k_sim_step_secs
            );

            sandbox.step(
                actions,
                ray,
                music_clock.beats_at(step_end),
                k_sim_step_secs
            );

            input.end_step();

            if (exit_after_steps.has_value()) {
                exit_after_steps.value()--;
                CC_LOG_DEBUG("Exiting after {} steps", exit_after_steps.value());

                if (exit_after_steps.value() <= 0)
                    return 0;
            }
        }

        // update the ui
        {
            imgui.new_frame(
                input,
                window.frame_input(),
                window.client_size(),
                now - previous
            );

            vespera::game::draw_sandbox_panel(
                sandbox,
                camera,
                audio_panel,
                now - previous,
                num_steps
            );

            ImGui::Render();
        }

        // render the frame
        const auto& packet = view.build(
            sandbox,
            camera,
            static_cast<float>(stepper.alpha()),
            window.client_size(),
            ImGui::GetDrawData()
        );

        if (!renderer.render_frame(window.client_size(), packet))
            cc::this_thread_sleep_secs(0.010); // minimized

        previous = now;
    }

    return 0;
}
