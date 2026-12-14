# M3 Flat slice: design

Date: 2026-12-10
Status: approved 2026-12-10
Roadmap: `docs/superpowers/specs/2026-11-16-vespera-engine-roadmap-design.md` (M3)

## Intent

M3 is the first time Vespera is something you play, not something you look at.
Flat, on a monitor: a ship flies a closed spline rail over a wireframe landscape, a chase camera follows it, one enemy flies ahead and fills the screen with bullets, and the player dodges with one stick and shoots back with the other.

What M3 exists to answer: **does dodging dense bullets at speed, on rails, feel right?**
Everything else (music, VR, looks, content) builds on that answer, so M3 stays a sandbox where that feel can be tuned live.

It also lays the wiring later milestones extend:
- the action layer, so M5's VR controllers drive the same game code
- the render packet, so M5 draws the same frame for two eyes
- the first procedural generators, so M8 has a pattern to grow

## Goals

1. A closed rail (spline), traversed at a constant speed, with a chase camera that never rolls.
2. A procedural wireframe landscape along the rail: a heightfield terrain, plus a grid of city blocks.
3. Twin-stick play through an action layer: gamepad, and keyboard plus mouse, mapped to the same actions.
4. One enemy firing a dense, tunable bullet pattern; the player's shots wear it down and it respawns.
5. Bullets: structure-of-arrays on the CPU, capacity of at least 10,000 live, drawn with one instanced draw call, about 1 ms of CPU per simulation step for update plus collision (Release build, dev machine).
6. An ImGui sandbox panel to tune the feel live and read the counters.
7. Windows and Linux equal, CI green on all three lanes, and the M3 blog post.

## Non-goals (for M3)

- A game loop with lives, death, results or menus (an endless sandbox; see Approaches).
- Beat sync: the enemy fires on a timer; M4 puts it on the beat.
- Looks: lines are one pixel wide and will shimmer, no bloom, placeholder colours. M6 owns the look.
- Generated ship and enemy hulls (M8), a bullet-pattern language (M9), more than one enemy or pattern type.
- Caching generator output in `blob-cache`: M3's generators run in milliseconds. M8 adds caching with the recipe editor.
- Rebindable controls or a bindings file: bindings are code in M3.
- Bullet simulation on the GPU (M10, only if the CPU version breaks its budget).

## Anti-goals

- Engine code under `src/` that knows about bullets, enemies or Vespera's rail rules.
- A frame that judders: the rail moves the whole view every frame, so the render must interpolate between simulation steps rather than show the last step.
- A bullet step that allocates.
- Sg types in game code: the game talks to the renderer only through the render packet.

## Constraints

- Everything from M2 holds: warnings are errors, shaped-core pinned at `c6c96c7` and never modified in place, Windows and Linux equal, three CI lanes, the owner writes the C++, the assistant owns CMake, presets and CI.
- Simulation: fixed step at 1/120 s (`k_sim_step_secs`), driven by `core::FixedStep`, which already exposes `alpha()` for interpolation.
- Rendering: sg Vulkan, `bgra8_unorm` swapchain, SGL shaders through the existing shader library and hot reload.
- What the pinned shaped-core offers, checked 2026-12-10:
  - pipelines set their topology, `line_list` included (`sg::primitive_topology`)
  - draws take an `instance_range`
  - SGL pipelines declare `depth_test`, `depth_write` and `depth_stencil_format = .depth32_float`; `ctx->transient.create_texture_2d` makes a per-frame depth target (sgl-cube does this)
  - per-frame data: `ctx->transient.create_buffer_from_data(cmd, data, usage)`; long-lived data: `ctx->persistent.create_buffer_from_data(data, usage)`
  - small per-draw values: an `@inline binding` in SGL, set with `pass.set_inline_constants(...)`
  - camera math: `tg::perspective_lh_zero_to_one`, `tg::look_at`, `tg::compose` (sgl-cube); typed-geometry is left-handed
  - no splines in typed-geometry: the rail's spline is Vespera's own code

## Approaches

Three decisions were taken with the owner on 2026-12-10.

**Where bullets live.**
- **A (chosen): in the rail's moving frame.** The enemy and every bullet have coordinates relative to a frame that travels with the ship; they become world positions only when drawn. Patterns stay readable on curves because the whole play field travels with the player, the way it does in Star Fox.
- B: in world space. More physical, but patterns smear on every curve, and keeping them readable becomes a level-design problem in M9.

**What a session is.**
- **A (chosen, for M3): an endless sandbox.** Closed rail, the enemy fires forever, a hit flashes the ship and adds to a counter, the enemy respawns after it is worn down, all tuning in ImGui.
- B: a short run with shields, enemy health, an end and a restart. Closer to a game, but its states and screens would be reshaped by M4's beat-synced waves and M9's content.

**How the game reaches the renderer.**
- **A (chosen): a render packet.** The game fills one plain struct per frame and hands it to `Renderer::render_frame`. The renderer draws lines and instanced bullets and knows nothing about rails or enemies. M5's VR renderer takes the same packet with two views.
- B: game code records its own sg passes. Less code now, but sg types spread through the game and M5 rewrites every pass for two eyes.
- C: a scene graph the renderer walks. Nothing needs one, and it would be an abstraction with a single user.

## Design

### Where the code goes

Engine (`src/`), reusable by a second on-rails or VR game:

| Directory | What |
|---|---|
| `src/input/` | the action layer: `Actions` per step from `InputState` |
| `src/rail/` (new) | closed spline, arc-length parameterisation, the rail frame at a distance |
| `src/render/` | the render packet, the line pass, the instanced bullet pass, the camera's view-projection |
| `src/gen/` (new) | heightfield terrain and city-grid generators, returning line lists |

Game (`game/vespera/`): the ship, the enemy, the bullet pool and its pattern, the player's shots, the chase camera's tuning, the sandbox ImGui panel, and the code that fills the render packet.

### The rail

- A closed Catmull-Rom spline through a handful of hand-placed control points in the game (centripetal parameterisation, so it never loops or cusps between points).
- **Arc-length parameterised**: a lookup table from distance to spline parameter, so constant speed is constant distance per step. The rail's length is the table's last entry; distance wraps modulo the length.
- **The frame at distance `s`**: position, forward (the tangent), and `right` and `up` built from world up, never from the curve's own normal. So the frame never rolls, and the horizon stays level (M5's comfort rule, adopted now). Pitch follows the rail's slope. The control points keep the slope well short of vertical, where world up and forward would be parallel; the rail asserts that.
- Engine code, game-agnostic: it takes control points and answers `frame_at(s)`.

### The play field

- The ship has a rail distance `s` that advances at a constant speed every step.
- The **play-field frame** is the rail frame at the ship's `s`. Play-field coordinates: `x` right, `y` up, `z` ahead along the rail.
- The ship moves in the `z = 0` plane, inside a rectangle (tunable half-width and half-height), steered by the move action.
- The enemy sits at a fixed `z` ahead (tunable, about 60 m), weaving slowly in `x` and `y`.
- **The play field is rigid** (assistant's call): every play-field object is placed with the one frame at the ship's `s`, not with the frame at its own `z`. The play field is a box that travels with the ship, and only the landscape bends underneath it. This is the reading of "bullets in the rail's frame" that keeps patterns exactly as designed.

### Bullets

- **Pool**: structure of arrays with a fixed capacity of 16,384, allocated once: position `x, y, z`, velocity `vx, vy, vz`, and age. Live bullets are the first `count` entries; a dead bullet is removed by moving the last live one into its slot. No allocation per step.
- **Update**, per step: integrate position, age, and remove bullets that passed behind the ship by a margin, left the play-field bounds, or outlived a maximum age.
- **Collision with the ship**: a bullet can only hit while crossing the ship's plane. For each bullet whose `z` went from positive to not positive this step, find its `x, y` where it crossed `z = 0` (a straight segment between the two steps) and compare the distance to the ship's centre with the hitbox radius. One pass over the arrays, no spatial structure: the crossing test throws away almost every bullet with one comparison. A hit removes the bullet, flashes the ship and counts.
- **Budget**: about 1 ms per step for update plus collision with 10,000 live bullets, in a Release build on the dev machine. Written as plain loops over the arrays so the compiler can vectorise them; no hand-written SIMD in M3.
- **The pattern** (game code, tunable in ImGui): the enemy fires bursts on a timer, each burst a ring of `N` bullets aimed back towards the ship's plane, rotating a fixed angle per burst so the rings form spiral arms. Parameters: bullets per ring, rings per second, rotation per ring, bullet speed, spread. The defaults reach at least 10,000 live bullets, so the budget is exercised by default.
- **The player's shots**: a small pool in the same layout, moving `+z` along the aim direction, tested against the enemy's sphere. The enemy has health; at zero it disappears and respawns after a short delay.

### The action layer

- `src/input/`: a function from `InputState` (plus the window's client size) to an `Actions` value, once per simulation step:
  - `move`: a 2D vector in `[-1, 1]²`
  - `aim`: either a stick direction (gamepad) or a cursor position in window pixels (mouse), tagged with which one
  - `fire`: held or not
- Bindings are code (`ActionBindings` with the defaults below); a bindings file waits until there is a reason.
- Gamepad: left stick moves, right stick aims, and the right stick past a threshold fires. Keyboard and mouse: WASD moves, the cursor aims, the left button fires.
- **Last device wins**: whichever device was touched last owns aiming, so the mouse cursor does not fight a stick.
- The game resolves a cursor aim by casting a ray through the cursor with the camera's inverse view-projection and intersecting the plane `z = aim distance` in the play field. The action layer knows nothing about cameras.
- **Both aims become an aim point on that plane** (owner's decision, 2026-12-10).
  The mouse's comes from the cursor ray.
  The stick's is the ship's `x, y` plus the stick vector times a tunable aim radius, so how far the stick is pushed sets how far off straight ahead the point sits; a released stick aims straight ahead.
  Shots fly from the ship towards the aim point, and a reticle (dynamic lines) is drawn there, for both devices.
- While ImGui wants the mouse or keyboard, those devices produce no actions (the M2 rule for Escape, extended).

### The camera

- The chase camera lives in the play-field frame: behind and above the ship, looking at a point ahead of it.
- It follows the ship's `x` and `y` only partly (tunable), so the ship visibly moves on screen and the horizon stays put.
- It never rolls: it uses the frame's `up`, which is built from world up.
- Perspective with `tg::perspective_lh_zero_to_one` (field of view tunable), far plane large enough for the landscape.

### Interpolation

- The game keeps the ship's rail distance and position for the previous and the current step.
- The render packet is built with `FixedStep::alpha()`: the play-field frame and the ship and camera are interpolated between the two steps.
- Bullets and shots are drawn at `position + velocity × (alpha − 1) × step`, without storing a previous position (assistant's call; they move in straight lines between steps).
  That is the same moment the ship and the frame are drawn at, between the previous and the current step, so what the screen shows near the ship is what the hit test saw.

### The render packet

Plain data, built by the game each frame, read by `Renderer::render_frame`:

- **view**: view-projection matrix and eye position (one view in M3; M5 makes it two)
- **dynamic lines**: world-space line segments with a colour each, for the ship, the enemy, shots and play-field guides; uploaded per frame as a transient buffer
- **bullets**: one instance per live bullet (world position, size, colour); uploaded per frame as one transient buffer and drawn with one instanced draw call
- **overlay**: the ImGui draw data, as in M2

The landscape does not travel in the packet: it is generated once, and the renderer uploads it into a persistent buffer through a separate call (`set_static_lines`). The packet refers to nothing GPU-side; the renderer owns every buffer.

### Render passes

One command list per frame, after the M2 frame structure (acquire, record, submit, wait), with two rendering scopes:
1. Clear colour and a transient `depth32_float` target.
2. Static lines (landscape) and dynamic lines: one line-list pipeline, depth tested and written, `view_projection` as an inline constant.
3. Bullets: one instanced draw of camera-facing quads (corners from the vertex index, each bullet a per-instance vertex attribute set: position, size, colour; found in Task 4, simpler than a storage buffer and a binding group per frame), with no depth test and no depth write.
   A bullet is never hidden: not by another bullet, and not by terrain or a building the rigid play field passes through on a curve (assistant's call; readability wins over depth).
4. The ImGui overlay in a second scope, color preserved and no depth target, as in M2 (found in Task 3: sr's ImGui pipeline is built with no depth format, so it cannot draw in a scope that has one).

`TrianglePass` retires; its GPU test is replaced by one for the new passes.

### Generators (`src/gen/`)

Pure functions of a seed and parameters, returning world-space line lists, deterministic:
- **Heightfield terrain**: a grid of heights from fractal value noise over the rail's surroundings, lowered along the rail so the ground never crosses it; drawn as grid lines.
- **City grid**: boxes on a regular grid with random heights, placed where the terrain is flat, never on the rail's corridor; drawn as box edges.

They take the rail (or a corridor test) as input, so they stay generic.
The corridor is the rail's own curve plus a margin wide enough for the play-field rectangle; on a curve the rigid play field can still poke out of it, which is why bullets ignore depth.

**What is live and what is fixed** (assistant's call): the rail's control points and the generator settings are fixed at startup, so the rail, its arc-length table and the landscape are built once.
Everything that is feel is live in ImGui: speeds, the pattern, the camera, the hitbox, the play-field size.
Live rail and landscape editing belongs to M8's recipe editor.

### Threads

Main thread only, as in M2. No new threads in M3.

## Checks

One runnable check per non-trivial piece, as in M1 and M2:
- rail: closed (start equals end), constant speed (equal distances give equal arc lengths within a tolerance), frames orthonormal, `right` horizontal (no roll)
- bullet pool: spawn, removal by swap, capacity limit, crossing collision (hits and near misses), no allocation after construction
- action layer: each binding produces its action; last device wins; ImGui capture suppresses
- generators: same seed gives the same output; nothing lands in the rail corridor
- the bullet budget: a Release-mode check that reports the time of a step with 10,000 live bullets; CI only runs it for correctness, since the ASan lane is not representative.
  Every preset builds Debug today, so the assistant adds a Release preset for this check (not a CI lane)
- GPU: the new passes render a known line and a known bullet into a readback texture, with zero validation errors (replaces `render_test_triangle`)
- hand checks on Windows: flying the loop is smooth (no judder), both control schemes work, the counters respond, the bullet step stays inside its budget with the default pattern

## Left to the builder

- File and type names inside the directories above.
- The control points and generator settings (fixed at startup), and the default speeds, sizes and colours (tunable in ImGui).
- How the arc-length table is sampled (resolution, search), within the constant-speed check's tolerance.
- The exact noise function, as long as it is seeded and deterministic.
- How lines and bullets are laid out on the GPU, within one line-list draw per buffer and one instanced bullet draw.

## Assistant's calls (owner may override)

- Engine and game split as in "Where the code goes", with the generators in `src/gen/`.
- Controls as in "The action layer", including last device wins.
- Placeholder looks: wireframe primitives for the ship and enemy, camera-facing quads for bullets.
- The rigid play field.
- The rail frame built from world up, so it never rolls.
- Bullets interpolated by velocity rather than a stored previous position.
- The landscape uploaded once through `set_static_lines` instead of travelling in the packet.
- A pool capacity of 16,384.
- Bullets drawn at the same interpolated moment as the ship.
- Bullets drawn without depth, so the landscape never hides them.
- The rail and the landscape fixed at startup; only feel settings are live.
- A Release preset for the bullet budget check.
