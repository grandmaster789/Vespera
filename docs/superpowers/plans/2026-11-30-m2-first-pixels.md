# M2 First Pixels Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.
>
> **For this project:** the owner implements the tasks (see the spec's
> "Working model"). The assistant explains each task before it starts and reviews
> it after. CMake, presets and CI steps are the assistant's, and so is the
> Task 2 experiment, which is throwaway code outside the engine.

**Goal:**
- The game renders through sg's Vulkan backend into its M1 window, on Windows and
  Linux.
- It clears the screen and draws a triangle from an SGL shader.
- Editing the shader while the game runs changes the triangle within about a
  second.
- A Dear ImGui overlay draws on top, fed by a platform backend Vespera writes.
- The main loop is paced by presenting with vsync.

**Architecture:**
- `main` creates the `sg::context` (`sg::create_vulkan_context`) and hands it to
  the renderer. The renderer never creates a context, so M5 can pass in the one
  `sxr` creates for the headset instead.
- `src/render/` owns everything GPU-side: the swapchain, the shader library, the
  triangle pass and the ImGui draw. Its public headers name sg types only through
  `shaped-graphics/fwd.hh`; the rest hides behind a private `Impl`, as in M1.
- The scene is a separate piece (`TrianglePass`) that records into any colour
  target. The renderer points it at the swapchain's back buffer, and the GPU test
  points it at a headless swapchain it can read back.
- The ImGui renderer half is shaped-rendering's `sr::imgui_routine`. The platform
  half (`src/ui/`) is Vespera's, written once for both OSes: it reads
  `InputState` and the window's per-frame text and wheel, and passes changes to
  `ImGuiIO`.
- SGL sources compile to SPIR-V **at runtime** through `slib::shader_library`.
  The build only generates typed C++ from them, which needs `uv` and the `sgl`
  tool at build time.

**Tech Stack:**
- C++23, CMake 3.28, Ninja; presets `win-clang`, `linux-clang`, `linux-clang-asan`.
- shaped-core `c6c96c7`: adds `shaped-graphics` + `shaped-graphics-vulkan`,
  `shaped-shader-library`, `shaped-graphics-language` and `shaped-rendering`
  (which brings the vendored Dear ImGui 1.92.8-docking).
- Vulkan 1.3 with `VK_EXT_descriptor_buffer` and `VK_EXT_robustness2` (sg's
  device floor). Windows: the Vulkan SDK. Linux: `libvulkan-dev`, Mesa drivers.
- `uv` at build time (shader package generator).

**Spec:** `docs/superpowers/specs/2026-11-16-vespera-engine-roadmap-design.md`

**Decisions taken at the design review (2026-11-30):**
- **A. No DXC to start.** SGL compiles through its own SPIR-V writer. Task 2
  checks that it handles vertex and pixel stages; if it doesn't, DXC is added.
  DXC on Linux is unverified: shaped-core's root `CMakeLists.txt:276` says ssc::dxc
  compiles on both platforms, while its other comments say Windows-only. If the
  native writer fails and DXC doesn't build on Linux either, stop and re-plan.
- **B. One ImGui platform backend for both OSes,** fed from engine input plus two
  small window additions (typed text, per-frame wheel).
- **C. GPU tests run on lavapipe** on the Linux CI lanes, and report "skipped"
  where there is no Vulkan device (Windows CI).

## Global Constraints

- Everything from M1 still holds: warnings are errors, shaped-core is pinned and
  never modified in place, Windows and Linux are equal, CI passes on all three
  lanes, naming follows the existing code.
- New dependencies in M2: the Vulkan loader, the shaped-core libraries above, `uv`
  at build time. No SDL, no DXC (unless Task 2 says otherwise), no xkbcommon, no
  xcb-keysyms.
- **A missing Vulkan SDK is a configure error,** not a quietly missing backend.
  sg skips its Vulkan backend with only a status message when `find_package(Vulkan)`
  fails; Vespera checks for the target and stops.
- **Exit code 77 means "no usable Vulkan device".** `main` and the GPU test log an
  error and return 77; CTest treats 77 as skipped (`SKIP_RETURN_CODE`). Any other
  failure is a real failure.
- **A skip must not pass where a GPU is expected.** When the environment variable
  `VESPERA_REQUIRE_GPU=1` is set, "no usable Vulkan device" returns 1 instead of 77.
  The Linux CI lanes set it, so a lavapipe that lacks sg's device floor turns CI
  red instead of skipping every GPU test into a green run.
- The swapchain format is `bgra8_unorm`, not an sRGB format:
  `sr::imgui_routine` asserts on sRGB targets. Colour is not gamma-correct in M2;
  M6's HDR target and tonemap pass fix that.
- Debug builds enable sg's validation layers, and a validation message at error
  level is logged as an error. "Zero validation errors" is checked by the GPU test
  and by hand.
  `enable_validation_layers` is best-effort: a missing layer means no messages,
  which looks the same as no errors. So the GPU test first confirms the layer is
  active (Task 2 finds out how) and fails if it isn't.

**Scope cuts (one line each):**
- **Views:** one. The spec's list of views arrives with VR in M5.
- **Depth buffer, vertex buffers, textures:** none needed for a triangle.
- **ImGui extras:** no cursor shapes, clipboard, IME, multi-viewport or docking
  into OS windows. The default ImGui font, not Inter.
- **xcb text input:** printable keysyms only (Latin-1 and Unicode keysyms). No
  dead keys or compose sequences; xkbcommon arrives if a text field ever needs
  them.
- **Input capture:** ImGui's `WantCaptureMouse`/`WantCaptureKeyboard` are exposed,
  but M2's game step has no input worth blocking. M3's action layer respects them.
- **Frame pacing beyond vsync:** none. No frame-time smoothing, no MAILBOX (sg
  offers only `vsync` and `immediate`).

## Review Focus

1. **Shutdown order.** The GPU may still be using the swapchain, pipelines and
   ImGui buffers when `main` returns. Expected:
   - the renderer advances the epoch and waits for `idle_completion()` before
     anything GPU-side is destroyed
   - the context outlives the renderer
   - the ImGui context (`ImGuiPlatform`) outlives the renderer, because the
     renderer's ImGui textures belong to it. In `main`: context, then
     `ImGuiPlatform`, then `Renderer`, destroyed in reverse.

   Validation reports a violation; checked by the GPU test and by hand in Tasks 3
   and 6.
2. **Minimised window.** A minimised window has a 0×0 client area, and sg skips
   resizing to 0×0. Expected: the renderer skips the frame, and the loop sleeps
   briefly instead, because vsync no longer paces a loop that doesn't present.
   Without that the loop spins one core at 100 %. Checked by hand in Task 3.
3. **Resize.** sg rebuilds the swapchain inside `acquire_backbuffer` when the
   surface size changes. Expected: everything sized per frame (the ImGui display
   size, the triangle's viewport) comes from the acquired target's
   `width()`/`height()`, never from a size cached at startup. Checked by hand in
   Tasks 3 and 6 (on Linux; the Windows window is a fixed-size popup).
4. **A broken shader edit.** Expected: the game keeps drawing the last good
   triangle, and the compile error is logged once per edit, not once per frame.
   slib keeps the last good shader; the renderer must not re-acquire the pipeline
   every frame while the error stands. Checked by hand in Task 5.
5. **The fixed step under vsync.** Present blocks for the display interval, so a
   60 Hz display runs about 2 steps of 120 Hz per frame. Expected: `game_runs`
   still exits after N steps, and a 5 s breakpoint stall still runs at most 8
   steps afterwards (M1's check, repeated with the real pacing). Checked in
   Task 3.

---

### Task 1: Build plumbing (assistant)

**Files:**
- Modify: `CMakeLists.txt`, `CMakePresets.json` if needed,
  `.github/workflows/ci.yml`.

**What changes:**
- `SC_LIBRARIES` gains `shaped-rendering`. Its closure brings sg, slib, SGL,
  blob-cache, babel and imgui.
- `SC_BUILD_TOOLS=ON` before `add_subdirectory`, so the `sgl` tool exists for
  `sc_add_shader_package`. `EXCLUDE_FROM_ALL` keeps the build to what Vespera
  links plus `sgl`.
- `vespera_engine` links `shaped-rendering` and `shaped-graphics-vulkan`.
- A configure error when the `shaped-graphics-vulkan` target doesn't exist,
  naming the Vulkan SDK as the likely cause.
- CI:
  - `uv` on every lane (Astral's `setup-uv` action).
  - Windows: the Vulkan SDK (headers and loader for the build). No driver, so
    GPU tests skip with 77.
  - Linux: `libvulkan-dev`, `mesa-vulkan-drivers` (lavapipe),
    `vulkan-validationlayers`. The Linux lanes set `VESPERA_REQUIRE_GPU=1`.
- Local setup the owner does once:
  - Windows: `winget install astral-sh.uv`.
  - WSL: `uv` (Astral's installer or `pipx install uv`), and
    `sudo apt install libvulkan-dev vulkan-tools vulkan-validationlayers`.

- [ ] **Step 1:** Make the changes.
- [ ] **Step 2: Verify:** configure and build `win-clang` and `linux-clang-21`
  locally; all M1 tests still pass. Note the cold build time with the new
  libraries in `docs/blog/notes/m2.md`.
- [ ] **Step 3: Verify in CI:** all three lanes green. Also print `vulkaninfo
  --summary` on the Linux lanes, which answers whether lavapipe offers
  `VK_EXT_descriptor_buffer` (needed for decision C).
- [ ] **Step 4: Commit** `build: shaped-core graphics libraries and Vulkan in CI`.

---

### Task 2: Experiment, SGL to SPIR-V without DXC (assistant)

**Why first:** two sgl docs disagree on whether the native SPIR-V writer handles
vertex and pixel stages, and shaped-core's sgl-cube example refuses to build on
Vulkan without DXC. Everything after this task depends on the answer.

**Files:** throwaway, in the assistant's scratchpad. Nothing is committed except
the findings.

- [ ] **Step 1:** Write a minimal `triangle.sgl` (vertex positions from the vertex
  index if SGL has that builtin, otherwise a 3-vertex buffer) and a small program
  that, on a Vulkan context: creates the shader library, adds the package,
  acquires the pipeline, clears a 64×64 target, draws, and reads the pixels back
  (`cmd->download.bytes_from_texture`, the pattern in sg's
  `tests/present/present-test.cc`).
  The target is a headless swapchain where `ctx->supports_headless_present()`
  holds. That needs `VK_EXT_headless_surface`, which lavapipe likely has and a
  desktop Windows driver may not. Where it doesn't hold, use an offscreen colour
  texture instead (sg's `backends/vulkan/tests/vulkan-raster-test.cc`), which
  `TrianglePass::record` accepts just as well.
- [ ] **Step 2: Verify:** the centre pixel has the triangle's colour and a corner
  has the clear colour, on Windows (real GPU) and in WSL (lavapipe), with zero
  validation errors and the validation layer confirmed active.
- [ ] **Step 3:** Record in this plan, before Task 3 starts:
  - native writer works for vertex and pixel stages: yes or no (no means try DXC,
    see decision A)
  - the exact calls that worked: how the generated package finds the library, the
    pipeline acquire, how validation messages are counted
    (`set_message_callback` is documented on the Vulkan config but its
    declaration wasn't found yet), and how to confirm the layer is active
  - which target the GPU test uses: headless swapchain everywhere, or offscreen
    texture
  - whether SGL has a vertex-index builtin

**Findings:** _(filled in by Step 3)_

---

### Task 3: Context, swapchain and clear

**Files:**
- Create: `src/render/renderer.h`, `src/render/renderer.cpp`
- Modify: `game/vespera/main.cpp`

**Interfaces:**
- Consumes: `platform::NativeWindow` (M1), `sg::create_vulkan_context`,
  `sg::native_window`, `ctx->try_create_swapchain`, the frame calls below.
- Produces:
  ```cpp
  namespace vespera::render {
      class Renderer {
      public:
          // ctx comes from outside: sg::create_vulkan_context when flat, sxr in M5.
          static cc::result<Renderer> create(sg::context_handle ctx, const platform::NativeWindow& window);
          ~Renderer(); // waits for the GPU to go idle before releasing anything

          // Acquires, records, submits and presents one frame, then waits until
          // at most buffer_count frames are in flight. That wait paces the loop.
          // Returns false and does nothing while the window has no area.
          // overlay: ImGui's draw data for this frame (ImGui::GetDrawData() after
          // ImGui::Render()), or nullptr for none. Task 3 passes nullptr; Task 6
          // starts passing it.
          bool render_frame(ImDrawData* overlay);

      private:
          struct Impl;
          std::unique_ptr<Impl> m_Impl;
      };
  }
  ```

**sg facts:**
- Map `NativeWindow` field by field. Win32: `sg::native_window::from_win32(hwnd)`.
  xcb: there is no helper, so fill `{.platform = sg::window_platform::xcb,
  .display = connection, .window_id = window}`.
- One frame: `acquire_backbuffer()` → `ctx->create_command_list()` →
  `{ auto pass = cmd->raster.render_to({.color_targets = {rt.cleared(colour)}}); }` →
  `submit_command_list_and_present(*swapchain, std::move(cmd))` →
  `advance_epoch()` → `cc::async_blocking_get(ctx->epochs_in_flight_completion(buffer_count))`.
- Shutdown: `advance_epoch()`, then `cc::async_blocking_get(ctx->idle_completion())`.
- sg rebuilds the swapchain on resize and on `VK_ERROR_OUT_OF_DATE_KHR` by itself.
- The sg docs `concepts/context.md:62` and `concepts/presentation.md:58-64` show
  an older `advance_epoch(buffer_count)` signature. The code is right, the docs
  are stale.

- [ ] **Step 1:** Implement `Renderer` with a clear to one colour. Enable
  validation layers in debug builds.
- [ ] **Step 2:** In `main`: create the context (no device: log and return 77),
  then the renderer, and call `render_frame()` once per loop pass after the
  steps. Remove the M1 sleep and `scoped_scheduler_tick`; while `render_frame()`
  returns false, sleep about 10 ms instead (Review Focus 2).
- [ ] **Step 3:** CTest (assistant): `SKIP_RETURN_CODE 77` on `game_runs`. Measure
  how long `game_runs` takes on the slowest lane (lavapipe under ASan, with
  context creation and runtime shader compiles) and resize its `TIMEOUT 10`,
  which was sized for a loop without a GPU.
- [ ] **Step 4: Run all tests.** Expected: everything passes locally; on Windows
  CI `game_runs` reports skipped.
- [ ] **Step 5: Check by hand:**
  - the window shows the clear colour, with zero validation messages
  - minimise: CPU use stays low; restore: drawing resumes
  - Linux: resize the window; the clear covers it with no validation errors
  - Escape exits with code 0 and no validation errors at shutdown
  - the 5 s breakpoint stall: the next frame runs at most 8 steps
- [ ] **Step 6: Commit** `render: Vulkan context, swapchain and clear`.

---

### Task 4: The triangle

**Files:**
- Create: `src/render/shaders/triangle.sgl`
- Create: `src/render/triangle_pass.h`, `src/render/triangle_pass.cpp`
- Create: `tests/render/test_triangle.cpp`
- Modify: `src/render/renderer.cpp`
- Modify (assistant): `CMakeLists.txt`: `sc_add_shader_package` for
  `src/render/shaders`, and `SKIP_RETURN_CODE 77` on the GPU test.

**Interfaces:**
- Produces:
  ```cpp
  namespace vespera::render {
      // The M2 scene: one triangle on a clear colour, into any colour target.
      class TrianglePass {
      public:
          // Acquires the pipeline. The shader library must exist and hold the package.
          static cc::result<TrianglePass> create(sg::context& ctx, sg::pixel_format target_format);

          // Re-acquires the pipeline if the shader changed since the last call (Task 5).
          void refresh(sg::context& ctx);

          // Clears target and draws the triangle into it.
          void record(sg::command_list& cmd, const sg::render_target_view& target) const;
      };
  }
  ```
  The exact acquire calls come from Task 2's findings.

- [ ] **Step 1: Write the GPU test first.** It fails to build until
  `TrianglePass` exists. The test: create a Vulkan context (none: return 77, or 1
  under `VESPERA_REQUIRE_GPU=1`), the shader library with the package, and a
  64×64 `bgra8_unorm` target (the kind Task 2 chose); record one frame with
  `TrianglePass`; read it back. Assert:
  - the validation layer is active
  - the centre pixel has the triangle's colour, the corner pixels the clear
    colour
  - zero validation messages at error level
- [ ] **Step 2:** Write `triangle.sgl` and `TrianglePass`, and switch the renderer
  from its plain clear to `TrianglePass::record`.
- [ ] **Step 3: Run all tests.** Expected: the GPU test passes locally on both
  OSes and on the Linux CI lanes, and reports skipped on Windows CI.
- [ ] **Step 4: Check by hand:** the triangle appears in the window, centred, and
  stays centred when the Linux window is resized.
- [ ] **Step 5: Commit** `render: triangle from SGL`.

---

### Task 5: Shader hot reload

**Files:**
- Modify: `src/render/renderer.cpp`, `src/render/triangle_pass.cpp`

**slib facts:**
- One `slib::shader_library` per process. Every package (Vespera's and
  `sr::add_shader_packages` for ImGui in Task 6) is added before
  `start_hot_reload()`, which asserts otherwise.
- Development builds watch the real source files: the generator bakes in the
  absolute `SOURCE_DIR`. Windows uses OS notifications; Linux polls every 200 ms
  (`reload_config::interval_ms`).
- A broken edit keeps the last good shader, and `last_error()` says why.
- slib does not rebuild your pipelines. Compare the shader's `generation()` with
  the one the pipeline was built from, and re-acquire when it moved
  (shaped-core's `examples/graphics/sgl-cube/sgl_cube.cc:289-299, 414-428`). sg's
  pipeline cache is keyed by content, so re-acquiring returns the new pipeline.
- `ctx->routines.tick()` once per frame re-initialises render routines after a
  reload (it matters for ImGui in Task 6).

- [ ] **Step 1:** Create the library in the renderer, call `start_hot_reload()`
  after adding the packages, and call `TrianglePass::refresh` each frame.
- [ ] **Step 2: Check by hand, on both OSes:**
  - change the triangle's colour in `triangle.sgl` and save: the window shows the
    new colour within about a second
  - save a syntax error: the old triangle stays, the error is logged once
  - fix the error: the triangle updates again
- [ ] **Step 3: Commit** `render: shader hot reload`.

---

### Task 6: ImGui platform backend and overlay

**Files:**
- Create: `src/ui/imgui_platform.h`, `src/ui/imgui_platform.cpp`
- Modify: `src/platform/window.h`, `src/platform/windows/window_windows.cpp`,
  `src/platform/linux/window_xcb.cpp`
- Modify: `src/render/renderer.h`, `src/render/renderer.cpp`
- Modify: `game/vespera/main.cpp` (one demo window)

**Interfaces:**
- Window addition, filled during `poll_events` and reset at the start of each
  call:
  ```cpp
  namespace vespera::platform {
      struct FrameInput {
          std::vector<char32_t> m_Text;      // characters typed during the last poll_events
          float                 m_Wheel = 0; // wheel notches during the last poll_events
      };

      // in class Window:
      [[nodiscard]] const FrameInput& frame_input() const;
  }
  ```
- Produces:
  ```cpp
  namespace vespera::ui {
      // Dear ImGui's platform half, for both OSes: engine input in, ImGuiIO events out.
      class ImGuiPlatform {
      public:
          ImGuiPlatform();  // creates the ImGui context with the renderer's required flags
          ~ImGuiPlatform(); // destroys it

          // Sends what changed since the last call, then ImGui::NewFrame().
          void new_frame(
              const input::InputState&       input,
              const platform::FrameInput&    frame_input,
              tg::vec2i                      display_size,
              double                         delta_secs
          );

          [[nodiscard]] bool wants_mouse() const;
          [[nodiscard]] bool wants_keyboard() const;
      };
  }
  ```
- Per frame in `main`: `poll_events` → steps → `imgui.new_frame(...)` → build the
  UI → `ImGui::Render()` → `renderer.render_frame(ImGui::GetDrawData())`. The
  renderer draws the overlay after the triangle. It never calls into ImGui's
  frame functions itself.
- Construction order in `main`: context, `ImGuiPlatform`, `Renderer`. The
  renderer's ImGui textures belong to the ImGui context, so it must go first at
  shutdown (Review Focus 1).

**ImGui facts:**
- Required at context creation (from `sr::imgui_context::create`,
  `shaped-rendering/src/shaped-rendering/imgui_context.cc:209-246`):
  `io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures |
  ImGuiBackendFlags_RendererHasVtxOffset`,
  `io.Fonts->TexDesiredFormat = ImTextureFormat_RGBA32`, `io.IniFilename = nullptr`.
- ImGui wants changes, not state: `AddKeyEvent(key, down)` only when a key's down
  state differs from the last frame. Keep the last sent state per key and per
  mouse button. That is what makes it safe to read `InputState`, whose edges
  belong to the simulation steps.
- Key mapping: `e_Key` → `ImGuiKey`. Modifiers go through `ImGuiMod_Ctrl`,
  `ImGuiMod_Shift`, `ImGuiMod_Alt`, `ImGuiMod_Super`.
- Text: Windows needs `TranslateMessage` back and `WM_CHAR`, joining UTF-16
  surrogate pairs. xcb: read the keyboard map once with core xcb's
  `xcb_get_keyboard_mapping` (refresh it on `MappingNotify`), pick the keysym for
  the key and the Shift state, and convert: keysyms 0x20-0xFF are Latin-1 code
  points, and `0x01000000 + cp` is Unicode `cp`. No extra library.
- Overlay draw: `sr::imgui_routine::prepare(*cmd, ImGui::GetDrawData())` before
  the pass, then `cmd->raster.render_to({.color_targets = {rt.preserved()}})` and
  `sr::imgui_routine::execute(pass, frame)` inside it
  (`shaped-rendering/docs/imgui.md`, `examples/vdoc/cube-editor/cube_app.cc:180-188`).
- `sr::add_shader_packages(lib)` before `start_hot_reload()` (Task 5).

- [ ] **Step 1:** Add `FrameInput` to both windows.
- [ ] **Step 2: Write `ImGuiPlatform`,** and draw the overlay in the renderer.
- [ ] **Step 3:** In `main`, show one ImGui window: frame time, steps this frame,
  and a text field.
- [ ] **Step 4: Run all tests.** They pass, with the GPU test unchanged.
- [ ] **Step 5: Check by hand, on both OSes:**
  - the overlay draws on top of the triangle and follows the window size
  - hover, click and drag work; the wheel scrolls a long list
  - typing in the text field works, including Shift for capitals; Backspace,
    arrows, Home/End and Ctrl+A/C/V work as far as ImGui handles them without a
    clipboard
  - alt-tab while holding a key: ImGui doesn't see it stuck
  - zero validation errors, including at shutdown
- [ ] **Step 6: Commit** `ui: ImGui platform backend and overlay`.

---

### Task 7: Notes and blog post

**Files:**
- Create: `docs/blog/notes/m2.md`. Add to it during Tasks 1-6, not after.
- Create: `docs/blog/002-first-pixels.md`

- [ ] **Step 1:** Keep notes as each task lands. Likely material:
  - what a frame is in sg: acquire, record, present, epochs
  - why the renderer takes its context from outside
  - SGL compiled at runtime, and what hot reload costs to support
  - ImGui's platform/renderer split, and why change events instead of state
  - the cold build time with the graphics libraries
- [ ] **Step 2:** The owner drafts the post. The assistant fact-checks it, and
  adds a diagram if one helps, such as one frame's data flow.
- [ ] **Step 3: Commit** `docs: M2 notes and blog post`.

---

## Unverified at the time of writing

Checked by the task named, not assumed:
- The native SGL SPIR-V writer handles vertex and pixel stages: Task 2.
- DXC builds and works on Linux, should Task 2 need it: Task 2.
- How a generated package finds the shader library: Task 2.
- How validation messages are counted, and how to confirm the layer is active:
  Task 2. (`set_message_callback` is mentioned in `vulkan_context.hh:50`; its
  Vulkan declaration wasn't found yet.)
- The Windows GPU supports headless present; otherwise the GPU test uses an
  offscreen texture: Task 2.
- SGL has a vertex-index builtin: Task 2.
- lavapipe on the CI image offers `VK_EXT_descriptor_buffer`: Task 1, Step 3.
- Which GitHub action installs the Vulkan SDK on the Windows lane: Task 1.
