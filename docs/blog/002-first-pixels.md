# M2: First pixels

M1 ended with a native window, keyboard, mouse and gamepad input, and a fixed-step loop, all drawing into a black rectangle. M2 gets the first pixels on screen: an orange triangle from an SGL shader that hot-reloads while the game runs, and a Dear ImGui overlay on top, rendered through shaped-core's Vulkan backend and paced by vsync.

![Vespera at the end of M2: the SGL triangle on the blue-grey clear, with the Dear ImGui overlay showing frame time, simulation steps, a text input and a scrolling list](images/m2-first-pixels.png)

## Bringing in the graphics libraries

Adding `shaped-rendering` to `SC_LIBRARIES` pulls in the rest of shaped-core's graphics stack: `shaped-graphics` (`sg`), `shaped-shader-library` (`slib`), `shaped-graphics-language` (SGL), `blob-cache`, `babel` and the vendored Dear ImGui. It also turns `SC_BUILD_TOOLS` on so the build compiles the `sgl` command-line tool; `sc_add_shader_package` runs it through `uv` at build time to generate typed C++ bindings for each shader package, starting with `shaped-rendering`'s own `sr_sgl_shaders`.

You can feel that addition immediately in the build. A cold `win-clang` build went from M1's handful of targets to 790 build steps and 172 seconds on the development machine. In WSL (`linux-clang-21`), building from `/mnt/d` took 625 steps and 254 seconds.

Two small traps showed up before any rendering code ran.

**A missing Vulkan SDK is only a status message in `sg`.** When `find_package(Vulkan)` fails, `sg` quietly skips building `shaped-graphics-vulkan`. Because Vespera renders only through Vulkan, letting configure succeed without that target just delays the failure. `CMakeLists.txt` now checks that `TARGET shaped-graphics-vulkan` exists right after `add_subdirectory(extern/shaped-core ...)` and stops with a `FATAL_ERROR` naming what to install on Windows and Linux.

**Window-system and Vulkan headers on Linux.** At configure time, `sg`'s Vulkan backend probes for window-system headers. In WSL it found `xcb/xcb.h` and `wayland-client.h`, not `X11/Xlib.h`. `xcb/xcb.h` is the one Vespera needs; if those headers were missing when `sg` was configured, creating an xcb swapchain would fail at runtime rather than at build time. And when I upgraded WSL past Ubuntu 24.04's older 1.3.275 Vulkan headers using LunarG's Ubuntu repository, `libvulkan-dev` turned out not to include the headers at all: LunarG splits them into a separate `vulkan-headers` package, whereas Ubuntu's own archive bundles them into `libvulkan-dev`.

One more once-per-checkout piece came along with `slib`: `blob-cache` stores compiled shaders in SQLite (`%LOCALAPPDATA%\shaped-core\blob-cache.db` on Windows, `~/.cache/shaped-core/blob-cache.db` on Linux). On a fresh checkout without SQLite fetched, `sg` logs `"cache degraded to always-miss"` and recompiles the shaders on every run. Running `uv run extern/shaped-core/extern/sqlite/fetch-sqlite.py` once before configuring pulls in the pinned SQLite amalgamation and turns the persistent cache on.

## The context comes from outside

`Renderer::create` takes an `sg::context_handle` from its caller and never creates a context of its own.

The main reason is M5. In VR, OpenXR dictates which physical GPU must be used and what instance and device extensions the runtime needs, so `shaped-xr`'s `sxr::system::create_context()` will create the `sg::context` to the headset runtime's spec. In flat mode, `main` calls `sg::create_vulkan_context` itself and hands the result to `Renderer`.

That boundary already paid off twice in M2:

- **`main` decides on validation and "no GPU" policy.** Debug builds (`#ifdef CC_DEBUG`; Release defines `CC_RELEASE` instead of defining `CC_DEBUG` to 0) enable the Vulkan validation layers on the config passed to `sg::create_vulkan_context`. If context creation fails because there is no usable Vulkan device, `main` returns exit code `77` so CTest records `game_runs` as skipped on the headless Windows CI runner, or returns `1` when `VESPERA_REQUIRE_GPU=1` is set on the Linux CI lanes so a broken software driver fails loud instead of skipping into a green run.
- **The GPU test needs no window.** `render_test_triangle` creates its own Vulkan context with validation forced on, confirms `VK_LAYER_KHRONOS_validation` is listed by `vkEnumerateInstanceLayerProperties`, and renders straight into an offscreen texture using the same `TrianglePass` that `Renderer` uses.

## What a frame is

With `sg`, one frame is a short sequence: acquire the back buffer from the swapchain, record a command list, submit and present, advance the epoch, and wait until few enough epochs are in flight. Because `sg` uses `clean-core`'s async completions for GPU work and readbacks, `main` sets up a `cc::scoped_async_homes` scheduler right after `Engine`, before creating any `sg` object, and `Renderer`'s destructor advances one final epoch and waits on `ctx->idle_completion()` before releasing GPU resources.

Waiting on `epochs_in_flight_completion` is also what paces the main loop. With vsync enabled, the swapchain frees a back buffer once per display refresh, so M1's post-frame sleep and `cc::scoped_scheduler_tick` are gone.

![One frame in M2, from OS poll and simulation steps through ImGui to Renderer::render_frame and the vsync epoch wait](images/m2-frame.png)

Three details in that flow mattered right away.

**Waiting with `buffer_count() - 1`.** `sg`'s documentation says to wait with `swapchain->buffer_count()`. Doing that triggered a validation error on every frame: `VUID-vkAcquireNextImageKHR-semaphore-01779`, because `sg`'s Vulkan swapchain indexes its acquire semaphores by frame-in-flight slot and reuses one while its previous wait is still pending. Turning `sg`'s validation flag off hid the message, and injecting the layer through `VK_INSTANCE_LAYERS` on the same binary brought it straight back, so it is a real `sg` bug rather than an artifact of how validation was enabled. Waiting with `buffer_count() - 1` keeps one fewer epoch in flight and avoids the reuse; I wrote the issue up locally as `bug-sg-vulkan-acquire-semaphore-reuse` to report upstream.

**A minimised window has a `0×0` client area.** On Windows, minimising the window drops `client_size()` to `0×0`. `sg` skips resizing the swapchain when the new extent is empty, but calling `acquire_backbuffer()` would still call `vkAcquireNextImageKHR` and risk an out-of-date rebuild at `0×0`. `Renderer::render_frame` therefore checks for a non-positive width or height and returns `false` before touching the swapchain. When that happens, vsync is no longer blocking the loop, so `main` sleeps for 10 ms instead of spinning a core.

**`ctx->routines.tick()` sits at the very top of `render_frame`.** Render routines such as `sr::imgui_routine` only start and advance their internal state inside `routines.tick()`. Putting that call before the `0×0` early return ensures routine work still progresses while minimised.

On Windows, I ran the Task 3 hand checks on an NVIDIA RTX 3070 Ti Laptop: the blue-grey clear (`(0.1, 0.2, 0.3, 1.0)`) came up with zero validation messages, minimising dropped CPU usage to 0 %, Escape exited cleanly with code 0, and pausing in the debugger for five seconds still ran at most eight catch-up simulation steps on resume. In WSL under WSLg (Release build on Mesa 25.2.8), the clear also filled the window while resizing and sat at 0 % CPU when minimised.

## A triangle from one SGL file

Before wiring shaders into the engine, I wanted to be sure we did not need to pull in DXC. Two SGL docs disagreed on whether shaped-core's native SGL-to-SPIR-V writer handled vertex and pixel stages, and `sgl-cube` refused to build on Vulkan without DXC. A quick throwaway test settled it: the native writer handles both stages cleanly, and SGL has an `@vertex_index` builtin.

That keeps `src/render/shaders/triangle.sgl` tiny. There is no vertex buffer; `main_vs` computes the three corners directly from `@vertex_index v: int`, `main_ps` outputs solid orange `float4(1.0, 0.5, 0.0, 1.0)`, and the `pipeline` block sets `cull = .none` and `format = .host` so `TrianglePass` can supply the swapchain's `bgra8_unorm` format at runtime:

```sgl
@pixel struct target:
    color: float4

struct pixel_input:
    @position position: hpos4

@vertex fun main_vs(@vertex_index v: int) -> pixel_input:
    let x = if v == 0 => -0.5 else (if v == 1 => 0.5 else 0.0)
    let y = if v == 2 => 0.5 else -0.5
    return {
        position = hpos4(x, y, 0.0, 1.0)
    }

@pixel fun main_ps(p: pixel_input) -> target:
    return {
        color = float4(1.0, 0.5, 0.0, 1.0)
    }

pipeline:
    vertex = main_vs
    pixel  = main_ps
    cull   = .none
    format = .host
```

At build time, `sc_add_shader_package` turns that file into `<vespera_shaders.hh>` and a generated `vespera_shaders.cc` compiled inside `vespera_engine`. Because `vespera_engine` builds with warnings as errors and the generated C++ uses shaped-core's designated-initializer style (leaving default fields omitted), that single generated `.cc` file gets `-Wno-missing-designated-field-initializers`. Only one `slib::shader_library` may exist per process, so `Renderer::Impl` declares it between `m_Context` and `m_Swapchain` to guarantee it outlives the pipeline and is destroyed before the Vulkan context.

To test the pass without depending on a desktop window—and because the Windows NVIDIA driver reports `supports_headless_present() == false` (no `VK_EXT_headless_surface`)—`render_test_triangle` renders into a 64×64 offscreen `bgra8_unorm` texture with `render_target | copy_src` usage and downloads the bytes back with `cmd->download.bytes_from_texture(...)`. It checks that the centre pixel `(32, 32)` is orange `BGRA (0, 127, 255)`, all four corners `(0, 0)`, `(63, 0)`, `(0, 63)` and `(63, 63)` match the clear colour `BGRA (76, 51, 25)`, and the validation error counter is zero.

From Task 4 onwards, the Windows hand checks ran on an NVIDIA RTX 4070 Ti SUPER: the test passed, the orange triangle appeared centred on the blue-grey clear, and validation stayed completely quiet.

## Hot reload is staged, not automatic

Calling `m_ShaderLibrary.start_hot_reload()` starts `slib`'s file watcher after all shader packages are registered (using OS file notifications on Windows and a 200 ms poll on Linux). When you save `triangle.sgl`, the watcher thread recompiles the SGL source in the background—but it does not rebuild your Vulkan pipeline, and it does not immediately bump the shader stage's `generation()` counter either.

The reload is staged on the shader asset until the render thread calls `acquire(ctx)` on that stage. Inside `acquire()`, the stage promotes the newly compiled shader and increments its `generation()`.

![Staged SGL hot reload across the file-watcher thread and TrianglePass::refresh on the render thread](images/m2-hot-reload.png)

Once that mechanism is clear, `TrianglePass::refresh` is straightforward:

1. Call `main_vs->acquire(ctx)` and `main_ps->acquire(ctx)` every frame (which is just a fast lookup when nothing changed) and sum their generations.
2. When the sum differs from `m_BuildGeneration`, re-acquire the raster pipeline from `ctx.cached.acquire_raster_pipeline(...)`. Because `sg`'s pipeline cache is keyed by content, re-acquiring after a reload builds and returns the new pipeline; the old handle is replaced while in-flight epochs finish, the same way shaped-core's `sgl-cube` example does it.
3. Read `stage_generation(ctx)` in `TrianglePass::create` *before* acquiring the pipeline, so an edit that lands mid-build is caught on the next frame instead of being lost.

If an edit has a syntax or type error, `slib` keeps the last good shader and records the compiler message on `stage->last_error()`. `TrianglePass::refresh` collects `last_error()` across both stages and compares the combined string against `m_ReportedError`, logging it only when it changes. In the hand check on the RTX 4070 Ti SUPER, saving a colour change updated the triangle within a moment, saving a syntax error kept the previous triangle on screen and logged the compiler error once, and fixing the file reloaded cleanly again.

## Half an ImGui backend

Dear ImGui splits cleanly into two halves: a platform backend that feeds inputs in, and a renderer backend that draws `ImDrawData*` out. `shaped-rendering` already provides the renderer half in `sr::imgui_routine` (which requires `bgra8_unorm` rather than an sRGB target, so gamma-correct rendering waits for M6's HDR target and tonemap pass). Vespera only needed to write the platform half, `ImGuiPlatform` in `src/ui/`, once for both operating systems.

Three things shaped `ImGuiPlatform`:

**ImGui wants change events, not state.** Our `InputState` from M1 holds `m_Down` flags plus per-step latches that are cleared by `end_step()` inside the simulation loop. By the time the UI updates once per frame, the simulation steps have already consumed those latches. `ImGuiPlatform` therefore ignores the step latches and diffs `m_Down` for every key, the three mouse buttons and the four modifier groups (`ImGuiMod_Ctrl`, `Shift`, `Alt`, `Super`) against what it sent on the previous frame, calling `io.AddKeyEvent` or `io.AddMouseButtonEvent` only when a state flips. Because focus loss already calls `InputState::release_all()`, alt-tabbing with a key held automatically sends the matching key-up event to ImGui.

**Text and the mouse wheel are per-frame, not per-step.** A frame that runs zero simulation steps (or two) still needs to deliver every typed character and wheel notch to the UI exactly once. `Window` now fills a `platform::FrameInput` (`m_Text` and `m_Wheel`) during `poll_events`, reset at the start of each poll:

- On Windows, `poll_events` calls `TranslateMessage` again so `WM_CHAR` arrives with UTF-16 code units. The handler joins high (`0xD800..0xDBFF`) and low (`0xDC00..0xDFFF`) surrogate pairs into a `char32_t`, filters out control characters (`< 0x20`) and DEL (`0x7F`) because those reach ImGui as key events, and swallows `WM_SYSCHAR` so pressing Alt+letter does not make Windows beep. Code review caught two bugs in my first version of `WM_CHAR` before the hand checks: I had confused low surrogates for high ones (which broke emoji), and I had filtered characters to ASCII only (which dropped `é`).
- On X11, `window_xcb.cpp` fetches the server's keyboard map with `xcb_get_keyboard_mapping` (and reloads it on `XCB_MAPPING_NOTIFY`), picks column 0 or column 1 depending on `Shift`, and maps printable Latin-1 keysyms (`0x20..0x7E`, `0xA0..0xFF`) and Unicode keysyms (`0x01000000 + codepoint`) to `char32_t`. When X11 auto-repeat sends a `KeyRelease`/`KeyPress` pair with matching timestamps, the backend still drops the pair for `ButtonState` edges, but now calls `append_text(next)` before freeing the repeated press so holding a key in a text box repeats its character.

**`routines.tick()` and pass ordering.** Two details in `Renderer::render_frame` are easy to miss. First, if you forget `m_Context->routines.tick()`, `sr::imgui_routine` never initializes its shaders, `execute` quietly declines to draw, and no error is logged. Second, `sr::imgui_routine::prepare(*cmd, overlay)` must be recorded on the command list *before* opening the raster pass that calls `sr::imgui_routine::execute(pass, frame)`, and that pass must open its colour target with `render_target.preserved()` so the triangle drawn in the first pass stays underneath. Also, `ImGuiPlatform` is constructed before `Renderer` in `main` so the ImGui context outlives the GPU textures that `sr::imgui_routine` creates for it.

While an ImGui text field has keyboard focus (`imgui.wants_keyboard()`), `game_step` ignores Escape so clearing or cancelling a text edit does not close the game. On the RTX 4070 Ti SUPER, typing (including `é`), Home/End/Delete (`e_Key` gained `home`, `end`, `insert`, `del`, `page_up` and `page_down`), mouse-wheel scrolling, window dragging and alt-tabbing with a key held all worked with zero validation errors.

## The platform tax again

As in M0 and M1, keeping Windows and Linux equal uncovered issues that had nothing to do with our own rendering logic.

**WSL's lavapipe crashes once shaders run.** In Task 3, clearing the swapchain worked fine in WSL on Ubuntu 24.04's Mesa 25.2.8. As soon as Task 4 ran the triangle shaders, five runs in WSL produced four segfaults and one hang. `gdb` placed the crash inside `libvulkan_lvp.so` under `sg`'s `retire_completed_epochs`, and Valgrind pinpointed the cause: a lavapipe worker thread writes 8 bytes at offsets 16 and 8 bytes *before* an 11,592-byte block lavapipe allocated in `vkCreateDevice`, corrupting glibc's heap chunk header. The Task 3 clear only survived because it never ran a shader on lavapipe's worker threads. Since we haven't tracked down the upstream fix, I'm leaving "Mesa 25.2.8 crashes in lavapipe" as a local observation, and the WSL resize and overlay hand-checks wait until I move WSL to a newer Mesa build. (CI runs Ubuntu 26.04, where both Linux lanes pass without issue.)

**LeakSanitizer vs. `vkDestroyInstance`.** On the `linux-clang-asan` CI lane, LeakSanitizer first flagged a 128-byte block allocated inside lavapipe during `vkCreateInstance`, which we suppressed narrowly in `tests/lsan.supp`. Once Task 4 ran shaders, LSan reported two 56-byte blocks from lavapipe's shader threads with every stack frame shown as `<unknown module>`. The cause is the Vulkan loader: `vkDestroyInstance` `dlclose`s the driver library before the process exits, so when LeakSanitizer scans at exit the driver's memory mappings are gone and any driver-internal state looks like an unreferenced allocation from an unknown module. Setting `VK_LOADER_DISABLE_DYNAMIC_LIBRARY_UNLOADING=1` in CTest's environment for the GPU tests keeps `libvulkan_lvp.so` mapped through exit, and the ASan lane went green.

On the ASan lane, `game_runs` (60 simulation steps under `xvfb-run` on lavapipe) took 1.05 s back in Task 3 when it only cleared the screen, jumped to 3.6 s in Task 4 when the first frame compiled the triangle shader at runtime, and ran in 2.25 s in the latest CI run with the ImGui overlay enabled (`render_test_triangle` took 1.60 s; on the plain `linux-clang` ARM64 lane they took 2.79 s and 2.12 s). Both tests use a 30-second CTest timeout.

## Where M2 ends

M2 ends with `vespera` opening its native window, clearing to blue-grey, drawing an orange SGL triangle with live shader hot-reload, rendering an interactive Dear ImGui overlay on top, and pacing the fixed-step loop from vsync. Both `game_runs` and `render_test_triangle` run on lavapipe across the x64 ASan and ARM64 Linux CI lanes with zero validation errors.

A few small edges remain open and documented:

- Local WSL hand-checks of Linux window resizing and the overlay wait on a newer Mesa in WSL, since Mesa 25.2.8 crashes in lavapipe once shaders run.
- X11 text input covers printable Latin-1 and Unicode keysyms with `Shift`, but does not handle Caps Lock or dead-key compose sequences.
- Because `ImGuiPlatform` diffs `InputState`'s `m_Down` flags once per frame, a sub-frame press-and-release inside a single `poll_events` call (such as a synthetic tap or a one-frame touchpad tap) is visible to gameplay's step latches in `InputState`, but invisible to ImGui's frame diff.

Next up is M3, the flat vertical slice: a chase camera, a spline rail, a procedural wireframe landscape, an action layer for twin-stick steering and aiming, and an enemy firing ten thousand instanced bullets inside a one-millisecond budget.
