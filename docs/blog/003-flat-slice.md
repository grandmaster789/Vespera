# M3: Flat slice

[M2](002-first-pixels.md) ended with a window, a triangle, and an ImGui overlay. M3 is the first time Vespera is something you can actually play: a ship flies a closed rail over a wireframe landscape, a chase camera follows it, one enemy ahead fills the space with bullets, and I can dodge with one stick and shoot back with the other.

![Vespera at the end of M3: the ship on its rail over wireframe terrain and city blocks, with the enemy firing a ring pattern and the sandbox panel for live tuning](images/m3-flat-slice.png)

The point of the milestone was not to make a game yet, but to answer a narrower question: does dodging dense bullets ([bullet hell](https://en.wikipedia.org/wiki/Bullet_hell) style) at speed, on rails ([rail shooter](https://en.wikipedia.org/wiki/Rail_shooter) style), feel right? So M3 is an endless sandbox with live tuning, instead of a run with lives and menus.

## The rail is a distance, not a parameter

The rail is a closed Catmull-Rom spline through 12 hand-placed control points (about 3.4 km around, 25 to 70 m up). I used [centripetal parameterization](https://en.wikipedia.org/wiki/Centripetal_Catmull%E2%80%93Rom_spline) (knots spaced by the square root of the distance between points) so uneven spacing does not make the curve kink or loop, and the spline still passes through every control point.

![The M3 rail from above: a closed 3,407 m loop through 12 numbered control points, colored by height from 25 to 70 m, inside its 30 m corridor and the landscape's extent, with distance 0 and the direction of travel marked and the tightest turn, about 94 m in radius, near point 7](images/m3-rail.png)

The catch is that the spline's own parameter does not move at constant speed. If I advanced it by a fixed amount each step, the ship would speed up and slow down with the point spacing. `Rail::create` fixes that by building an [arc-length](https://splines.readthedocs.io/en/latest/euclidean/re-parameterization.html) table: 64 samples per segment, adding up the straight distances between them. `frame_at(distance)` binary-searches that table and evaluates the real spline at the interpolated parameter, so positions stay smooth between table entries while the rail moves at constant meters per second.

The frame itself is built from world up, not from the curve's own normal:

```cpp
result.m_Right = tg::normalize(tg::dual(tg::cross(k_world_up, forward)));
result.m_Up    = tg::dual(tg::cross(forward, result.m_Right));
```

That means the horizon never rolls. The price is that a near-vertical rail has no defined right, so `create` refuses any rail where `|forward.y| > 0.95`. The control points stay well below that.

Two small details mattered here. `tg::cross(a, b)` returns a [bivector](https://en.wikipedia.org/wiki/Bivector) in [typed-geometry](https://github.com/solidean/shaped-core/tree/main/libs/base/typed-geometry): the oriented plane spanned by `a` and `b`, not a vector. Its dual, the vector perpendicular to that plane, is the usual cross product, so that's `tg::dual(tg::cross(a, b))`. And forward is a central finite difference of the position (±0.001 in parameter), not the analytic derivative of the [Barry-Goldman pyramid](https://splines.readthedocs.io/en/latest/euclidean/catmull-rom-barry-goldman.html) (the spline evaluated as three rounds of linear blends). The tests pin the boring cases that catch sign mistakes: looking along `+z` gives right `+x` and up `+y`, local `x/y/z` maps to right/up/forward, and 1 m across the loop's seam (0.5 m either side of the wrap) measures 1 m, so the loop closes without a kink.

There is one wrap-around trap. The rail is a loop, so interpolating between a distance near the end and one near the start must take the short way around. `lerp_wrapped` does that and is pinned by the test (`990 -> 10` at `t = 0.5` lands at `0`, not halfway around the whole track).

## The play field travels with the ship

Every play-field object lives in rail coordinates: `x` right, `y` up, `z` ahead along the rail. The ship moves in the `z = 0` plane, the enemy sits ahead at a fixed `z`, and bullets travel in that space.

The important decision was to make the play field rigid. `SandboxView` evaluates one rail frame at the ship's interpolated distance, then places the ship, enemy, bullets, shots and reticule with that same frame. It does *not* use a different frame for each object's own `z`.

That sounds less physical, but it keeps the pattern readable. If bullets were bent along the curve, a ring fired 60 m ahead would be sheared by the curve between the enemy and the ship. With one frame, the pattern on screen is exactly the pattern the simulation produced. The cost is that a straight play field can poke out of a bent valley on a tight turn, so the landscape can cut through it. That is why bullets ignore depth and the corridor is wider than the play field (30 m radius against a 12 m half width).

![The play field on the rail's tightest turn (94 m) seen from above: on the left the rigid box, one frame at the ship, with straight bullet paths from the enemy and its far corner 11 m outside the corridor; on the right a frame per z, where the box and the bullet paths bend with the rail](images/m3-rigid-play-field.png)

Interpolation has the same "keep the moments aligned" rule. The simulation runs at a fixed 120 Hz ([M1's clock](001-window-and-input.md#a-clock-that-survives-stalls)), and a frame usually lands between two steps; `FixedStep::alpha()` says how far, from 0 to 1, as in Glenn Fiedler's [Fix Your Timestep!](https://gafferongames.com/post/fix_your_timestep/). The ship and the frame are interpolated between the previous and current simulation step. Bullets store no previous position; they move in straight lines, so their previous position is just `position - velocity * dt`. Drawing them at `position + velocity * alpha * step` would extrapolate them up to one step into the future. At 22 m/s and 120 Hz that is up to 18 cm, half the 0.35 m hitbox. Instead they are drawn at `position + velocity * (alpha - 1) * step`, which puts them at the same moment as the ship.

![A timeline between the previous and the current simulation step: the ship and frame are drawn at alpha between them; a bullet drawn at p + v·alpha·step lands one step ahead of the ship, while p + v·(alpha − 1)·step lands at the same moment](images/m3-interpolation.png)

## The action layer keeps devices out of the game

The simulation reads `Actions`, never keys, mouse positions or stick axes. `ActionMapper::map` runs once per step, before `InputState::end_step()` clears edges and deltas (the [step latches from M1](001-window-and-input.md#input-becomes-data)).

Movement is WASD plus the left stick added together and clamped to length 1, so a diagonal or two devices at once is not faster than one. Aim belongs to the device that used it last: the mouse takes it by moving or by a left-button press, the right stick by leaving its [deadzone](001-window-and-input.md#one-gamepad-without-hot-plug-notifications). The stick is checked last, so it wins a tie in the same step. Firing uses the held button, but ownership uses the press; holding fire while steering with the stick does not steal the aim back every step.

ImGui capture is per device, not global: Dear ImGui reports `io.WantCaptureMouse` and `io.WantCaptureKeyboard` separately each frame ([its FAQ](https://github.com/ocornut/imgui/blob/master/docs/FAQ.md#q-how-can-i-tell-whether-to-dispatch-mousekeyboard-to-dear-imgui-or-my-application)), and the action layer drops only the captured device. A click on the panel neither fires nor takes the aim, typing in a text field does not move the ship, and the gamepad is never suppressed. A disconnected pad contributes nothing, whatever its last values were. If it owned the aim when it disappeared, the source stays `stick` with a zero vector, so the reticule sits on the ship until the mouse moves again.

I have not hand-checked a real gamepad on this machine, but the mapping is covered by `input_test_actions`.

## One frame, two scopes, one packet

The renderer still owns the [Vulkan context boundary from M2](002-first-pixels.md#the-context-comes-from-outside): `main` creates the context and passes it to `Renderer::create`. The game never includes an `sg` header. It fills a plain `RenderPacket` each frame (view-projection, camera right/up, line span, bullet span, ImGui draw data) and hands it to `render_frame`. The static landscape is uploaded once through `set_static_lines`.

![One frame in M3: fixed simulation steps (input, ActionMapper, the cursor ray, Sandbox::step), then once per frame the ImGui panel, SandboxView::build and the RenderPacket, then Renderer::render_frame with the scene scope, the overlay scope and the vsync wait](images/m3-frame.png)

`SandboxView` owns the vectors behind those spans and reuses them, so building a packet allocates nothing once warm. The renderer copies the spans into transient GPU buffers before returning.

The frame itself is two raster scopes on one command list. The scene scope clears color and a transient `depth32_float` target, draws static and dynamic lines depth-tested, then draws bullets. The overlay scope preserves the color target and has no depth, because `sr::imgui_routine`'s pipeline is built without a depth format. Per-frame buffers are filled through the command list before the scene scope opens. The depth texture is transient, sized to the current back buffer and recycled with the [epoch](002-first-pixels.md#what-a-frame-is), so resize needs no special case.

```cpp
// slightly simplified
sg::rendering_info info;
info.color_targets        = { render_target.cleared(k_clear_color) };
info.depth_stencil_target = depth.as_depth_stencil_view().cleared(k_clear_depth);

auto pass = cmd->raster.render_to(info);
line_pass.draw(pass, view_projection, static_lines);
line_pass.draw(pass, view_projection, dynamic_lines);
bullet_pass.draw(pass, packet.m_View, bullets);
```

The camera uses typed-geometry's `tg::view_projection_f` (`look_at` plus `perspective_lh_zero_to_one`), left-handed like the rest of the code. The GPU gets `world_to_clip().to_mat()`. The cursor ray comes from `unproject(ndc_from_pixel(pixel + 0.5, client))`, so the aim reticule lands on the pixel center rather than a corner.

There were two small sharp edges. `tg` asserts on a non-positive aspect and NaN slips past a plain comparison, so `make_view_projection` treats any aspect that is not finite and positive as 1 (a minimised window would otherwise poison the matrix). And `tg::camera/view_projection.hh` does not compile as the first `tg` include at the pinned `c6c96c7` because of an include cycle through `hexahedron.hh`; `camera.h` includes `aabb.hh` first. I wrote that up, with a checked fix, in [`docs/upstream/bug-tg-hexahedron-include-cycle.md`](../upstream/bug-tg-hexahedron-include-cycle.md).

## Ten thousand bullets, no allocator

The bullets live in a fixed-capacity [structure of arrays](https://en.wikipedia.org/wiki/AoS_and_SoA) (one array per field, so the update loop streams through memory and is easy for the compiler to vectorize): `x, y, z, vx, vy, vz, age`, 16,384 slots, allocated once. Live bullets are the first `count` entries. Removing one moves the last live bullet into its slot, so the arrays stay dense.

`step` is deliberately boring. First it moves and ages everything in a branch-free loop:

```cpp
for (int i = 0; i < m_Count; ++i) {
    m_X[i]   += m_VX[i] * dt;
    m_Y[i]   += m_VY[i] * dt;
    m_Z[i]   += m_VZ[i] * dt;
    m_Age[i] += dt;
}
```

Then it walks backwards to test hits and bounds. Backwards matters because `remove(i)` pulls the last live bullet into `i`, and that last slot has already been checked. Bullets that cross `z = 0` this step get a straight-segment hit test at the crossing point; the test is `distance^2 < radius^2`, strict, so a radius of 0 never hits (the player's shots use that and collide with the enemy by a separate `remove_within` sphere test).

No previous position is stored. Since a bullet moves in a straight line, the crossing interpolation is just the current position minus one step of velocity, scaled to the crossing time.

The budget target was about 1 ms per step for update plus collision with 10,000 live bullets in a Release build. The pool test on `win-clang` measured 34.7 µs per step (32.9 µs on a second run) for 10,000 bullets. In the running sandbox with the live pattern I saw 11,222 live bullets, no dropped spawns, and a 0.08 ms bullet step. The capacity is 16,384, so the default pattern sits comfortably below the ceiling.

## The pattern that hit nothing

The enemy fires a ring aimed at the ship's plane, one ring per timer tick, each ring turned a little further. Ring and shot timers carry their leftover fraction into the next interval, so 15 rings/s stays 15 at 120 Hz; when nothing fires they are clamped to 0 so time does not bank up.

The first version had a satisfying bug. Every ring used the same cone, which meant that at the ship's plane the bullets landed on a hollow circle about 12 m around the enemy. A ship parked in the center took 0 hits in 60 simulated seconds. The fix was to vary the cone per ring by scaling spread with `sqrt(scale)`, stepping `scale` by the golden ratio (`0.618034`) modulo 1 so successive rings spread evenly over the disc by area. The golden-ratio step is the classic [additive recurrence](https://en.wikipedia.org/wiki/Low-discrepancy_sequence#Additive_recurrence): every next value lands in one of the largest remaining gaps, so no run of rings bunches up. The square root is there because area grows with the square of the radius: picking radii uniformly would crowd the bullets toward the center. After that change the same "sit in the center" probe took 172 hits, and the live count stayed in the same 11k range.

![Where 8 seconds of rings cross the ship's plane with the enemy weaving: before the fix, a thick band of hollow rings that never crosses the center; after, overlapping rings of varied width that fill the play field](images/m3-ring-fix.png)

Review also caught a smaller one: `m_RespawnSecs = 0` left the enemy at 0 health forever because the respawn timer never ran. The timer now lasts at least one step.

## A landscape that knows where the rail is

The landscape is two procedural generators returning line lists: a heightfield of fractal [value noise](https://en.wikipedia.org/wiki/Value_noise) (octaves summed as in Inigo Quilez's [fBm article](https://iquilezles.org/articles/fbm/)) and a grid of city blocks. Both talk to a `Corridor`, which samples the rail every 2 m as a closed polyline and answers "how far is this x/z point from the rail, and how high is the rail there?".

The plan had each generator take the rail and a yes/no corridor test. Both turned out to need the distance and the rail's height instead, and the city has to stand on the terrain, so `calc_terrain_height` is public and `generate_city` takes the terrain parameters too.

Terrain is capped by `rail height - clearance + max(0, distance - radius) * 0.5`, which makes a valley whose walls rise outside the corridor instead of a cliff at its edge. A city block is skipped when its center is within the corridor radius plus half its diagonal of the rail (so the whole square stays out, not just its corners), or when the ground rises more than the allowed slope. Blocks stand on their lowest corner and get a level top.

The rail's 12 points produce a 3,407 m loop. The landscape covers the rail's x/z extent plus 400 m and comes out to 42,876 line segments. One review bug was invisible in the generator test: the extent calculation first used `pt[1]` (height) for z, which cut the landscape short under the southern stretch (37,416 segments instead). After the fix it covers the full loop.

Review also caught a small but nasty corridor bug: `Corridor::nearest` only projected onto a segment when it had zero length (`<= 0` instead of `> 0`), so it was effectively measuring to the nearest sample point. The generator test could not see that, so I added a corridor test: with a 10 m spacing, every rail point is within 0.1 m of the polyline.

## Where M3 ends

At the end of M3, `vespera` is an endless flat sandbox. It flies a 3.4 km closed rail at constant speed, follows the ship with a chase camera, draws a wireframe terrain and city, spawns a dense bullet pattern from one enemy, lets the player dodge and shoot back, and exposes the whole feel in an ImGui panel.

The numbers that matter for the next milestones are small and concrete: 16,384 bullet slots, about 11k live under the default pattern, 0.08 ms for the bullet step in the live sandbox on `win-clang` Release (34.7 µs for 10,000 bullets in the pool test), 42,876 static landscape segments, and 15 tests passing on Windows.

The deliberate gaps are just as clear. There is no beat sync yet (the enemy fires on a timer), no game loop with lives or menus, no pretty rendering, and I still owe a real on-screen gamepad check. The next step is [M4](000-why-build-an-engine.md#vespera-roadmap): make the rhythm real, so the pattern and the feel stop being "a timer" and start landing on music.
