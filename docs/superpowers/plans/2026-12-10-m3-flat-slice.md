# M3 Flat Slice Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.
>
> **For this project:** the owner implements the tasks (see the roadmap's "Working model").
> The assistant explains each task before it starts and reviews it after.
> CMake, presets and CI steps are the assistant's.

**Goal:** an endless, tunable sandbox where a ship flies a closed spline rail over a wireframe landscape and dodges a dense bullet pattern from one enemy, with twin-stick controls on gamepad or keyboard and mouse.

**Architecture:**
- Engine (`src/`): the rail (`src/rail/`), the action layer (`src/input/`), the camera, render packet, line pass and bullet pass (`src/render/`), and the landscape generators (`src/gen/`). None of it knows about bullets, enemies or Vespera.
- Game (`game/vespera/`): the bullet pool, the enemy and its pattern, the player's shots, the chase camera, the sandbox panel, and the code that fills the render packet. Everything except `main.cpp` becomes a static library, `vespera_game`, so the tests can link it.
- The game talks to the renderer only through a `RenderPacket` per frame, plus one `set_static_lines` call for the landscape.
- Play-field objects live in the rail's moving frame (`x` right, `y` up, `z` ahead), placed in the world with the one frame at the ship's rail distance.

**Tech Stack:** C++23, CMake 3.28, Ninja; shaped-core `c6c96c7` (sg Vulkan, SGL, typed-geometry, clean-core, Dear ImGui); presets `win-clang`, `linux-clang`, `linux-clang-asan`, plus Release presets added in Task 6.

**Spec:** `docs/superpowers/specs/2026-12-10-m3-flat-slice-design.md` (approved 2026-12-10), under the roadmap `docs/superpowers/specs/2026-11-16-vespera-engine-roadmap-design.md`.

## Global Constraints

- Everything from M2 holds: warnings are errors, shaped-core pinned at `c6c96c7` and never modified in place, Windows and Linux equal, CI green on all three lanes, naming follows the existing code (`PascalCase` types, `snake_case` functions, `m_` members, `e_` enums).
- Simulation: fixed step `k_sim_step_secs = 1.0 / 120.0`, through `core::FixedStep`; render interpolates with `FixedStep::alpha()`.
- No allocation in a simulation step after startup (bullet pool, shots, pattern).
- Bullets: pool capacity 16,384; the default pattern reaches at least 10,000 live; update plus collision about 1 ms per step in a Release build on the dev machine.
- Play-field coordinates: `x` right, `y` up, `z` ahead along the rail; the ship is at `z = 0`.
- The rail frame is built from world up `(0, 1, 0)`: it never rolls.
- Bullets and shots are drawn at `position + velocity × (alpha − 1) × step`.
- Bullets are drawn with no depth test and no depth write.
- The rail and the landscape are fixed at startup; feel settings are live in ImGui.
- Game code never includes an sg header.
- New dependencies: none.
- Notes go to `docs/blog/notes/m3.md` as each task lands.

## Review Focus

1. **The ship's rail distance wraps** at the end of the loop: interpolating between `length − ε` and `ε` must not sweep backwards over the whole rail. Pinned by `lerp_wrapped` in Task 1.
2. **A minimised or zero-size window** gives an aspect of 0 or NaN: the camera must not produce NaNs, and the cursor ray must not divide by zero. Pinned in Task 3 (`make_view_projection` guard) and Task 8.
3. **The gamepad unplugs while it owns aiming**: aim falls back to straight ahead, never to a stale stick value. Pinned in Task 2.
4. **The pool is full** while the pattern keeps firing: spawns fail quietly and are counted, nothing else changes. Pinned in Task 6.
5. **Degenerate tuning from ImGui** (bullet speed 0, an enormous ring count): bullets still die by age, spawns stop at capacity. Pinned in Task 6 (zero-velocity bullet removed by age) and Task 7 (ring count clamped).

---

### Task 1: The rail

**Files:**
- Create: `src/rail/rail.h`, `src/rail/rail.cpp`
- Test: `tests/rail/test_rail.cpp`

**Interfaces:**
- Produces:
  ```cpp
  namespace vespera::rail {
      struct RailFrame {
          tg::pos3f m_Position;
          tg::vec3f m_Forward; // unit tangent
          tg::vec3f m_Right;   // unit, horizontal: m_Right.y == 0
          tg::vec3f m_Up;      // unit, cross(forward, right) in tg's left-handed frame

          // Right and up from world up (0, 1, 0), so the frame never rolls; forward must be unit and not vertical.
          [[nodiscard]] static RailFrame from_forward(tg::pos3f position, tg::vec3f forward);

          [[nodiscard]] tg::pos3f to_world(tg::vec3f local) const;     // local: x right, y up, z forward
          [[nodiscard]] tg::vec3f to_world_direction(tg::vec3f local) const;
      };

      class Rail {
      public:
          // Closed centripetal Catmull-Rom through the points; at least 4.
          // Error when fewer than 4 points, or when any frame's |forward.y| > 0.95 (too steep to build from world up).
          static cc::result<Rail> create(cc::span<const tg::pos3f> control_points, int num_samples_per_segment = 64);

          [[nodiscard]] float     length() const;
          [[nodiscard]] RailFrame frame_at(float distance) const; // distance wraps modulo length()
      };

      // a + (b - a) * t along a loop of the given length, taking the short way across the wrap
      [[nodiscard]] float lerp_wrapped(float a, float b, float t, float length);
  }
  ```

- [x] **Step 1: Write the failing test** `tests/rail/test_rail.cpp` (plain `main`, `CC_ASSERT_ALWAYS`, as in `tests/core/test_fixed_step.cpp`). Control points: 16 points on a circle of radius 200 at `y = 20`. Assertions:
  - `create` succeeds; `length()` within 1 % of `2π × 200`
  - `frame_at(0).m_Position` equals `frame_at(length()).m_Position` within 1e-3 (closed)
  - for `s` in steps of 7.3 over the loop: `distance(frame_at(s).pos, frame_at(s + 1).pos)` within 2 % of 1 (constant speed)
  - every sampled frame: the three axes unit length within 1e-4, pairwise dot within 1e-4, `m_Right.y` within 1e-4 of 0, and on this flat loop `m_Up` within 1e-3 of `(0, 1, 0)`
  - `RailFrame::from_forward(origin, (0, 0, 1))` gives right `(1, 0, 0)` and up `(0, 1, 0)` (pins the cross-product order)
  - `to_world({1, 0, 0})` equals `m_Position + m_Right`
  - `create` of 3 points fails; `create` of a vertical square `(0,0,0),(0,100,0),(100,100,0),(100,0,0)` (steep) fails
  - `lerp_wrapped(990, 10, 0.5, 1000)` is `0` (or `1000`, compare modulo length); `lerp_wrapped(10, 20, 0.5, 1000)` is 15
- [x] **Step 2: Run** `ctest --preset win-clang -R rail_test_rail`. Expected: build fails (no `rail/rail.h`).
- [x] **Step 3: Implement** `src/rail/rail.h/.cpp`. Build an arc-length table at `create` (sample each segment, accumulate chord lengths); `frame_at` binary-searches it and interpolates the parameter; forward is the normalised derivative, `right = normalize(cross(world_up, forward))` with tg's argument order checked against a test, `up = cross(forward, right)`.
- [x] **Step 4: Run** the test. Expected: PASS.
- [x] **Step 5: Notes** in `docs/blog/notes/m3.md`: why centripetal, why world up, the table's resolution.
- [x] **Step 6: Commit** `rail: closed spline with arc-length frames`.

---

### Task 2: The action layer

**Files:**
- Create: `src/input/actions.h`, `src/input/actions.cpp`
- Test: `tests/input/test_actions.cpp`

**Interfaces:**
- Consumes: `InputState`, `KeyboardState`, `MouseState`, `GamepadState` (M1).
- Produces:
  ```cpp
  namespace vespera::input {
      enum class e_AimSource : std::uint8_t { none, stick, cursor };

      struct Actions {
          tg::vec2f   m_Move;       // length <= 1; +y is up
          e_AimSource m_AimSource = e_AimSource::none;
          tg::vec2f   m_AimStick;   // valid when m_AimSource == stick; length <= 1; +y is up
          tg::pos2i   m_AimCursor;  // valid when m_AimSource == cursor; client pixels
          bool        m_Fire = false;
      };

      struct CaptureState {         // what ImGui holds this step
          bool m_Mouse    = false;
          bool m_Keyboard = false;
      };

      constexpr float k_stick_fire_threshold = 0.5f;

      class ActionMapper {
      public:
          [[nodiscard]] Actions map(const InputState& input, CaptureState capture); // once per simulation step
      private:
          e_AimSource m_LastAim = e_AimSource::none; // last device wins
      };
  }
  ```
- Bindings: left stick plus WASD move (summed, clamped to length 1; W is `+y`); right stick aims; right stick length > `k_stick_fire_threshold` fires; mouse movement or a left-button press makes the cursor the aim source; the left button held fires.

- [x] **Step 1: Write the failing test** `tests/input/test_actions.cpp`. Each case builds an `InputState` by hand:
  - nothing pressed: `m_Move == 0`, `m_AimSource == none`, `!m_Fire`
  - `D` and `W` down: `m_Move` is `(1, 1)` normalised
  - left stick `(1, 0)` plus `D`: `m_Move == (1, 0)` (clamped)
  - right stick `(0.3, 0)`: aim source `stick`, `!m_Fire`; right stick `(0.8, 0)`: `m_Fire`
  - then a mouse delta `(4, 0)` at position `(100, 50)`: aim source `cursor`, `m_AimCursor == (100, 50)`; then a right stick `(0.8, 0)` again: source `stick` (last device wins)
  - left button down with `CaptureState{.m_Mouse = true}`: `!m_Fire`, and the mouse does not take the aim source
  - `W` down with `CaptureState{.m_Keyboard = true}`: `m_Move == 0`
  - stick owns aim, then the gamepad disconnects (`m_Connected = false`, sticks zero): `m_AimStick == 0` (Review Focus 3)
- [x] **Step 2: Run** `ctest --preset win-clang -R input_test_actions`. Expected: build fails.
- [x] **Step 3: Implement** `ActionMapper::map` in `src/input/actions.cpp`.
- [x] **Step 4: Run** the test. Expected: PASS.
- [x] **Step 5: Commit** `input: action layer`.

---

### Task 3: Camera, render packet and the line pass

**Files:**
- Create: `src/render/camera.h`, `src/render/camera.cpp`, `src/render/render_packet.h`, `src/render/line_pass.h`, `src/render/line_pass.cpp`, `src/render/shaders/lines.sgl`
- Modify: `src/render/renderer.h`, `src/render/renderer.cpp`, `game/vespera/main.cpp` (pass an empty packet with the overlay), `CMakeLists.txt` (assistant: add `lines.sgl:*` to the shader package)
- Test: `tests/render/test_camera.cpp`, `tests/render/test_passes.cpp`

**Interfaces:**
- Produces:
  ```cpp
  // camera.h: tg's view_projection keeps the inverse, so the cursor ray is its unproject
  namespace vespera::render {
      // Left-handed, forward [0, 1] depth (tg::perspective_lh_zero_to_one + tg::look_at, as sgl-cube).
      // An aspect that is not finite or <= 0 is treated as 1 (Review Focus 2). The GPU takes .world_to_clip().to_mat().
      [[nodiscard]] tg::view_projection_f make_view_projection(tg::pos3f eye, tg::pos3f target, tg::vec3f up,
                                                               float fov_y_degrees, float aspect, float near_plane, float far_plane);

      // The ray through the centre of a client pixel (origin top-left), unit direction. A client size without area gives the centre ray.
      [[nodiscard]] tg::ray3f screen_ray(const tg::view_projection_f& view_projection, tg::pos2i pixel, tg::vec2i client_size);
  }

  // render_packet.h
  namespace vespera::render {
      struct LineVertex     { tg::pos3f m_Position; tg::vec4f m_Color; };                 // two per segment
      struct BulletInstance { tg::pos3f m_Position; float m_Size; tg::vec4f m_Color; };  // Task 4 draws these
      struct View {
          tg::mat4f m_ViewProjection;
          tg::vec3f m_CameraRight; // world space, for camera-facing quads
          tg::vec3f m_CameraUp;
      };
      struct RenderPacket {
          View                            m_View;
          cc::span<const LineVertex>      m_Lines;
          cc::span<const BulletInstance>  m_Bullets;
          ImDrawData*                     m_Overlay = nullptr;
      };
  }

  // renderer.h: replaces render_frame(client_size, overlay)
  bool render_frame(tg::vec2i client_size, const RenderPacket& packet);
  void set_static_lines(cc::span<const LineVertex> lines); // persistent; replaces the previous set; call outside a frame
  ```
- `LinePass` follows `TrianglePass`'s shape (`create(ctx, color_format)`, `refresh(ctx)`), and `draw(sg::rendering_scope&, const tg::mat4f& view_projection, const sg::buffer<LineVertex>&)` draws into a scope its caller opened (the renderer, or the GPU test). `lines.sgl`: `@inline binding` with `view_projection: mat4`; vertex input position plus color; `topology = .line_list`, `depth_test = true`, `depth_write = true`, `depth_stencil_format = .depth32_float`, `cull = .none`.
- Two scopes per frame. The scene: color cleared, a `ctx.transient.create_texture_2d` `depth32_float` target cleared to 1.0, static lines (persistent vertex buffer), then dynamic lines (`ctx.transient.create_buffer_from_data(*cmd, packet.m_Lines, sg::buffer_usage::vertex_buffer)`, created before the scope opens). Then the overlay in its own scope with the color preserved, as in M2: sr's ImGui pipeline is built with no depth format, so it can't draw in a scope with a depth target.

- [x] **Step 1: Write the failing tests.**
  - `test_camera.cpp`: eye `(0, 0, -5)`, target origin, up `(0, 1, 0)`, 60°, aspect 1: the origin projects to clip `(0, 0)`; `screen_ray` at pixel `(32, 32)` of a 65×65 client (its exact centre) points along `+z` within 1e-3; at pixel `(0, 32)` it points left (`x < 0`); aspect 0 and NaN give a matrix with only finite entries; client size `(0, 0)` gives the centre ray.
  - `test_passes.cpp` (GPU, exit 77 rules from M2): renders a 64×64 `bgra8_unorm` texture with the `test_camera` view (eye `(0, 0, -5)`, target origin, 60°), one static vertical line from `(0, -1, 0)` to `(0, 1, 0)` in red, and nothing else. Asserts: rows 24 and 40 have a red pixel in column 31 or 32 (the line spans rows 21 to 43); corners are the clear colour; zero validation errors.
- [x] **Step 2: Run** `ctest --preset win-clang -R "render_test_(camera|passes)"`. Expected: build fails.
- [x] **Step 3 (assistant):** add `lines.sgl:*` to `sc_add_shader_package`; give `render_test_passes` the GPU test properties (already by name prefix).
- [x] **Step 4: Implement** camera, packet, `LinePass`, the new `render_frame` and `set_static_lines`; `main` builds a packet with only `m_Overlay`.
- [x] **Step 5: Run** all tests. Expected: PASS; `render_test_triangle` still passes (removed in Task 4).
- [x] **Step 6: Commit** `render: camera, render packet and line pass`.

---

### Task 4: The bullet pass

**Files:**
- Create: `src/render/bullet_pass.h`, `src/render/bullet_pass.cpp`, `src/render/shaders/bullets.sgl`
- Delete: `src/render/triangle_pass.h/.cpp`, `src/render/shaders/triangle.sgl`, `tests/render/test_triangle.cpp`
- Modify: `src/render/renderer.cpp`, `tests/render/test_passes.cpp`, `CMakeLists.txt` (assistant: shader list)

**Interfaces:**
- Consumes: `RenderPacket::m_Bullets`, `View::m_CameraRight/m_CameraUp` (Task 3).
- `bullets.sgl`: `@inline binding` with `m_ViewProjection: mat4`, `m_CameraRight: vec3`, `m_CameraUp: vec3`; a `@vertex struct BulletInstance` whose members are all `@per_instance` (position `pos3`, size `float`, colour `float4`), so the packet's `BulletInstance` is the instance vertex buffer itself; six vertices per instance from `@vertex_index` (two triangles); corner = position + (right × cx + up × cy) × size / 2 (size is the full width); `depth_test = false`, `depth_write = false`, but `depth_stencil_format = .depth32_float` so it can draw in the scene scope; no blending. Host side: `BulletPass` has `LinePass`'s shape, with `draw(sg::rendering_scope&, const View&, const sg::buffer<BulletInstance>&)` binding the instance buffer and drawing `vertex_range = {0, 6}`, `instance_range = {0, count}`. (Changed in Task 4 from a `buffer[BulletInstance]` binding read by `@instance_index`: per-instance attributes need no binding group layout or a group per frame, and follow `LinePass` exactly.)
- `add_shader_packages` stays the one way in for tests; it moves from `triangle_pass.h/.cpp` to `renderer.h/.cpp`.

- [x] **Step 1: Extend** `test_passes.cpp`: a second frame with one bullet at the origin, size 1, green, and a static horizontal red line from `(-1, 0, -1)` to `(1, 0, -1)`, in front of the bullet and through the centre. Camera right `(1, 0, 0)`, up `(0, 1, 0)`. Asserts: pixels `(32, 31)` and `(32, 32)` are green (a depth-tested bullet would lose to the line there); column 20 has red in row 31 or 32 (the line is drawn: it spans columns 18 to 45, the bullet only 27 to 37); zero validation errors.
- [x] **Step 2: Run** it. Expected: FAIL (no bullet drawn).
- [x] **Step 3: Implement** `BulletPass` and record it after the lines in the same pass; delete `TrianglePass`, `triangle.sgl` and its test.
- [x] **Step 4: Run** all tests. Expected: PASS.
- [x] **Step 5: Commit** `render: instanced bullet pass`.

---

### Task 5: Landscape generators

**Files:**
- Create: `src/gen/corridor.h/.cpp`, `src/gen/hash.h`, `src/gen/terrain.h/.cpp`, `src/gen/city.h/.cpp`
- Test: `tests/gen/test_generators.cpp`

**Interfaces:**
- Consumes: `rail::Rail` (Task 1), `render::LineVertex` (Task 3).
- Produces:
  ```cpp
  namespace vespera::gen {
      // the rail seen from above, sampled every sample_spacing metres; built once, shared by both generators
      class Corridor {
      public:
          struct Nearest { float m_Distance; float m_RailHeight; }; // horizontal distance; the rail's y there
          Corridor(const rail::Rail& rail, float radius, float sample_spacing = 2.0f);
          [[nodiscard]] Nearest nearest(tg::pos2f xz) const;
          [[nodiscard]] float   get_radius() const;
      };

      struct TerrainParams {
          std::uint64_t m_Seed;
          tg::pos2f     m_Min, m_Max;    // world x/z extent
          int           m_CellsPerSide;  // grid resolution
          float         m_Amplitude;     // metres
          float         m_Wavelength;    // metres, of the largest octave
          int           m_Octaves;
          float         m_RailClearance; // the ground stays this far below the rail inside the corridor
          tg::vec4f     m_Color;
      };
      [[nodiscard]] float calc_terrain_height(const TerrainParams& params, const Corridor& corridor, tg::pos2f xz);
      [[nodiscard]] cc::vector<render::LineVertex> generate_terrain(const TerrainParams& params, const Corridor& corridor);

      struct CityParams {
          std::uint64_t m_Seed;
          tg::pos2f     m_Min, m_Max;
          float         m_BlockSize, m_StreetWidth;
          float         m_MinHeight, m_MaxHeight;
          float         m_MaxSlope; // ground rise per metre under a block beyond which it is skipped
          tg::vec4f     m_Color;
      };
      [[nodiscard]] cc::vector<render::LineVertex> generate_city(const CityParams& params, const TerrainParams& terrain, const Corridor& corridor);
  }
  ```
- Noise: seeded fractal value noise over the splitmix64 finalizer (`hash.h`). The terrain is `min(noise, rail height − clearance + max(0, distance − radius) × 0.5)`: a valley with walls rising at slope 0.5 outside the corridor. A city block is skipped when its centre is within radius + half its diagonal of the rail, or when its ground is steeper than `m_MaxSlope`; it stands on its lowest corner. The corridor radius the game passes is the play-field half-width plus a margin.
- (Changed in Task 5 from `rail` + `corridor_radius` arguments and an unused `CorridorTest`: both generators need the rail's height and distance, not a yes/no, and the city has to stand on the terrain, which the spec asks for: "placed where the terrain is flat".)

- [x] **Step 1: Write the failing test:** the Task 1 circle rail; terrain and city each generated twice with the same seed give identical vertex arrays; a different seed differs; the terrain has `4 × n × (n + 1)` vertices, the city a non-zero multiple of 24; no city vertex lies within the corridor radius of the rail; every terrain vertex within the corridor lies at least `m_RailClearance` below the rail's height there, and some vertex outside it rises above that (so the valley is exercised). Distances are measured to the circle, not through `Corridor`, with a 0.5 m tolerance the test asserts the spline keeps. `Corridor` itself: with a 10 m sample spacing, every point of the rail is within 0.1 m of the polyline (a nearest-sample search would be off by up to half the spacing).
- [x] **Step 2: Run** `ctest --preset win-clang -R gen_test_generators`. Expected: build fails.
- [x] **Step 3: Implement** both generators.
- [x] **Step 4: Run** it. Expected: PASS.
- [x] **Step 5: Commit** `gen: heightfield terrain and city grid`.

---

### Task 6: The bullet pool

**Files:**
- Create: `game/vespera/bullet_pool.h`, `game/vespera/bullet_pool.cpp`
- Test: `tests/game/test_bullet_pool.cpp`
- Modify (assistant): `CMakeLists.txt` (a `vespera_game` static library of `game/vespera/*.cpp` except `main.cpp`, headers included as `"vespera/<file>.h"`; `vespera` links it; tests under `tests/game/` link it). No new presets: `win-clang` and `linux-clang` already build Release (found in Task 6).

**Interfaces:**
- Produces:
  ```cpp
  namespace vespera::game {
      struct PlayBounds {
          float m_HalfWidth;  // |x| beyond this: removed
          float m_HalfHeight; // |y| beyond this: removed
          float m_Behind;     // z < -m_Behind: removed
          float m_Ahead;      // z > m_Ahead: removed
          float m_MaxAge;     // seconds
      };

      class BulletPool {
      public:
          static constexpr int k_capacity = 16384;

          BulletPool(); // the only allocation

          bool spawn(tg::pos3f position, tg::vec3f velocity); // false when full; counted in dropped()
          // Integrates, ages, removes out-of-bounds and old bullets, and removes and counts those that crossed z = 0
          // within hit_radius of ship_xy, at the x, y where they crossed. Returns the hits this step.
          int step(float dt, tg::vec2f ship_xy, float hit_radius, const PlayBounds& bounds);

          [[nodiscard]] int count() const;
          [[nodiscard]] int dropped() const;
          [[nodiscard]] tg::pos3f get_position(int idx) const;
          [[nodiscard]] tg::vec3f get_velocity(int idx) const;
      };
  }
  ```
- Structure of arrays (`x, y, z, vx, vy, vz, age`), removal by moving the last live bullet into the slot. The player's shots reuse `BulletPool` with their own instance (Task 7), so the hit test against the ship is skipped by passing `hit_radius = 0`.

- [x] **Step 1 (assistant):** the `vespera_game` library. Until `game/vespera/bullet_pool.cpp` exists, configuring fails with "No SOURCES given to target: vespera_game".
- [x] **Step 2: Write the failing test** `tests/game/test_bullet_pool.cpp`, with `dt = 1/120` and generous bounds:
  - spawn 3, step: count 3, positions moved by `velocity × dt`
  - a bullet at `z = -bounds.m_Behind - 1` is removed; the others keep their positions and velocities (swap removal)
  - fill to `k_capacity`: the next `spawn` returns false and `dropped() == 1` (Review Focus 4)
  - crossing hit: start `(0.5, 0, 0.05)`, velocity `(-24, 0, -12)`: crosses at `x = 0.4`; `hit_radius 0.45` → 1 hit, removed; same start with `hit_radius 0.35` → 0 hits (its end `x = 0.3` would have hit, so this pins the crossing interpolation)
  - a bullet at `(0, 0, 0.5)` moving `-z` slowly that does not reach `z = 0` this step: no hit
  - zero velocity at `(0, 0, 10)`: removed once its age passes `m_MaxAge` (Review Focus 5)
  - the budget: 10,000 bullets spread over the play field moving `-z`, 120 steps, log the average step time with `CC_LOG_INFO` (not asserted)
- [x] **Step 3: Run** `ctest --preset win-clang -R game_test_bullet_pool`. Expected: build fails.
- [x] **Step 4: Implement** `BulletPool` in plain loops over the arrays.
- [x] **Step 5: Run** the test (`win-clang` is the Release build). Expected: PASS; the logged step time is at most about 1 ms (note the number in `m3.md`). The log line only appears once `Engine::shutdown` flushes the log before unregistering its listener (found in Task 6).
- [x] **Step 6: Commit** `game: bullet pool`.

---

### Task 7: The sandbox simulation

**Files:**
- Create: `game/vespera/sandbox.h`, `game/vespera/sandbox.cpp`
- Modify: `game/vespera/bullet_pool.h/.cpp` (`remove_within`)
- Test: `tests/game/test_sandbox.cpp`

**Interfaces:**
- Consumes: `rail::Rail`, `input::Actions`, `game::BulletPool` (plus `remove_within`, added here), `tg::ray3f` (the plan's `render::Ray` was dropped in Task 3).
- Produces:
  ```cpp
  namespace vespera::game {
      struct SandboxSettings {   // all live in ImGui (Task 8)
          float m_RailSpeed = 40, m_HalfWidth = 12, m_HalfHeight = 7, m_ShipSpeed = 18, m_HitRadius = 0.35f;
          float m_EnemyZ = 60, m_EnemyWeave = 0.5f;           // weave: fraction of the half extents; 0 holds it still
          float m_AimDistance = 60, m_AimRadius = 20;
          float m_ShotSpeed = 120, m_ShotsPerSec = 12;         // clamped to [0, 120]
          int   m_BulletsPerRing = 256;                        // clamped to [1, 512]
          float m_RingsPerSec = 15;                            // clamped to [0, 120]
          float m_RingTurnDeg = 7.5f, m_BulletSpeed = 22, m_Spread = 0.2f; // spread: sideways metres per metre
          float m_EnemyHealth = 40, m_RespawnSecs = 2;
      };

      struct SandboxState {      // what Task 8 reads; play-field coordinates
          float     m_RailDistance, m_PreviousRailDistance;
          tg::pos2f m_Ship, m_PreviousShip;
          tg::pos3f m_Enemy;
          float     m_EnemyHealth, m_RespawnTimer;              // timer > 0: the enemy is gone
          tg::pos3f m_AimPoint;
          int       m_Hits;
          float     m_SecondsSinceHit, m_Time;
      };

      [[nodiscard]] tg::pos3f resolve_aim(const input::Actions& actions, tg::pos2f ship_xy,
                                          const tg::ray3f& cursor_ray_in_play_field, const SandboxSettings& settings);

      class Sandbox {
      public:
          static cc::result<Sandbox> create(cc::span<const tg::pos3f> rail_points);
          void step(const input::Actions& actions, const tg::ray3f& cursor_ray_in_play_field, float dt);

          SandboxSettings& settings();  const SandboxSettings& settings() const;
          const SandboxState& state() const;  const rail::Rail& rail() const;
          const BulletPool& bullets() const;  const BulletPool& shots() const;
      };
  }
  ```
- Pool bounds: twice the ship's rectangle, 5 m behind, 20 m beyond the enemy, 10 s maximum age. The enemy's sphere has a 2 m radius; one shot takes one health. Rings and shots fire on banked timers (the first on the first step), so the rate holds even when the interval isn't a whole number of steps.
- The defaults reach the spec's 10,000 live: a bullet lives about 60 m / 22 m/s ≈ 2.7 s, so 256 per ring × 15 rings/s ≈ 10,400 live. The builder may retune them in Task 8 but keeps at least 10,000 live, and records the values in `m3.md`.

- [x] **Step 1: Write the failing test** `tests/game/test_sandbox.cpp`:
  - `resolve_aim` with stick `(1, 0)`, ship `(2, 1)`, radius 20, distance 60: `(22, 1, 60)`; stick zero: `(2, 1, 60)`; source none: `(2, 1, 60)`; a cursor ray from `(0, 0, 0)` along `(0, 0, 1)`: `(0, 0, 60)`; a ray along `(1, 0, 0)` (parallel): `(2, 1, 60)`; a ray along `(0, 0, -1)` (away): `(2, 1, 60)`
  - `Sandbox` on the circle rail: after 120 steps of 1/120 s with no input, the rail distance advanced `m_RailSpeed` metres (within 1e-3) and the ship stayed at `(0, 0)`
  - with move `(1, 0)` for 10 s the ship's `x` stops at `m_HalfWidth`
  - after 1 s of steps the bullet count is `m_BulletsPerRing × m_RingsPerSec` within one ring (bullets fired from `z = 60` at 22 m/s are all still alive); `m_BulletsPerRing = 100000` is clamped to 512 (Review Focus 5)
  - fire held for 1 s spawns `m_ShotsPerSec` shots; shots that reach the enemy's sphere reduce its health; at 0 health the enemy is gone for `m_RespawnSecs`, then back at full health
- [x] **Step 2: Run** `ctest --preset win-clang -R game_test_sandbox`. Expected: build fails.
- [x] **Step 3: Implement** `resolve_aim` and `Sandbox::step`: advance the rail distance (wrapping), move and clamp the ship, weave the enemy, fire rings on a timer, fire shots towards the aim point, step both pools, apply shot hits to the enemy, count ship hits.
- [x] **Step 4: Run** the test. Expected: PASS.
- [x] **Step 5: Commit** `game: sandbox simulation`.

---

### Task 8: Presentation and the main loop

**Files:**
- Create: `game/vespera/sandbox_view.h`, `game/vespera/sandbox_view.cpp`
- Modify: `game/vespera/main.cpp`, `game/vespera/sandbox.h/.cpp` (`SandboxState::m_BulletStepSecs`, timed around the bullets' `BulletPool::step`)
- Test: `tests/game/test_sandbox_view.cpp` (Review Focus 2: a zero-size window gives a finite view-projection and cursor ray)

**Interfaces:**
- Consumes: everything above.
- Produces:
  ```cpp
  namespace vespera::game {
      struct ChaseCamera {          // live in ImGui
          float m_Behind = 9.0f, m_Above = 3.5f, m_LookAhead = 30.0f;
          float m_Follow = 0.35f;   // fraction of the ship's x/y the camera follows
          float m_FovY   = 70.0f;
      };

      // Builds the frame's packet into storage it owns (reused every frame, no allocation once warm).
      class SandboxView {
      public:
          explicit SandboxView(float step_secs); // for drawing bullets at (alpha - 1) x step
          const render::RenderPacket& build(const Sandbox& sandbox, const ChaseCamera& camera,
                                            float alpha, tg::vec2i client_size, ImDrawData* overlay);
          [[nodiscard]] tg::ray3f cursor_ray_in_play_field(tg::pos2i cursor, tg::vec2i client_size) const; // from the last build
      };

      void draw_sandbox_panel(Sandbox& sandbox, ChaseCamera& camera, double frame_secs, int steps_this_frame);
  }
  ```
- `build`: interpolate the rail distance with `rail::lerp_wrapped` and the ship's `x, y` linearly; take the frame at that distance; camera eye and target in play-field coordinates through the frame; bullets and shots at `position + velocity × (alpha − 1) × step`; ship, enemy, shots, reticle and the play-field rectangle as dynamic lines; ship flashes for 0.15 s after a hit.
- `main`: create the `Sandbox` with the rail's control points; generate terrain and city once and `renderer.set_static_lines`; each step `ActionMapper::map` with `CaptureState{imgui.wants_mouse(), imgui.wants_keyboard()}`, then `sandbox.step`; each frame `draw_sandbox_panel`, `view.build(..., stepper.alpha(), ...)`, `renderer.render_frame`. The M1 input logging goes; Escape still closes when the keyboard is not captured; `--exit-after-steps` still works (`game_runs`).
- The panel: frame ms, steps this frame, live bullets, dropped spawns, hits, enemy health, bullet step ms (timed around `BulletPool::step`), and sliders for every `SandboxSettings` and `ChaseCamera` field.

- [x] **Step 1: Implement** `SandboxView`, the panel and the new `main`.
- [x] **Step 2: Run** all tests. Expected: PASS, `game_runs` included (it now runs the sandbox for 60 steps).
- [x] **Step 3: Check by hand on Windows** (all but the gamepad, checked 2026-12-17; the gamepad check is still owed) (WSL waits for Mesa, as in M2):
  - the loop is smooth at speed: no judder on straights or curves, none at the loop's wrap point
  - gamepad: left stick moves within the rectangle, right stick moves the reticle and fires past half deflection
  - keyboard and mouse: WASD moves, the cursor places the reticle, the left button fires; touching the other device takes over aiming
  - ImGui: dragging a slider neither fires nor moves the reticle; typing in nothing moves the ship
  - the panel shows at least 10,000 live bullets with the defaults, and the bullet step time in a Release build is about 1 ms or less
  - hits flash the ship and count; the enemy dies and respawns
  - minimise and restore: no NaN, no validation errors
- [x] **Step 4: Commit** `game: sandbox view and main loop`.

---

### Task 9: Notes and blog post

**Files:**
- Modify: `docs/blog/notes/m3.md` (kept during Tasks 1-8)
- Create: `docs/blog/003-flat-slice.md`, images under `docs/blog/images/m3-*`

- [ ] **Step 1:** Make sure the notes cover: the rigid play field and why bullets live in the rail's frame; arc-length parameterisation; the never-rolling frame; interpolation and the `alpha − 1` fix; the crossing hit test and the measured step time; the render packet as the game/engine boundary; the action layer and last device wins.
- [ ] **Step 2:** The owner drafts the post; the assistant fact-checks it and adds diagrams (candidates: the play-field frame on a curved rail, one step's bullet data flow).
- [ ] **Step 3: Commit** `docs: M3 notes and blog post`.
