# M1: Window and input

At the end of [M0](000-why-build-an-engine.md#m0-foundation), Vespera could start, initialize clean-core, log a line and exit cleanly. For M1 I wanted to turn that into the skeleton of a game: a native window on Windows and Linux, keyboard, mouse and gamepad input, and a fixed-step loop that survives a debugger break without exploding afterwards.

There are still no pixels to show. This milestone is still about setting up infrastructure - a window to host the graphics in, reading from typical input devices, and making sure everything still works on both Windows and Linux.

This is how the pieces fit together at the end of M1. The game's `main` owns everything; the platform classes hide their OS backends behind a private `Impl`, and write into one shared `InputState`.

![Vespera's structure at the end of M1: core, platform and input, owned by the game's main()](images/m1-structure.png)

## Input becomes data

I had expected the pure input layer to live under `src/platform/`, but it landed in `src/input/` instead. That turned out to be the better boundary. `ButtonState`, `KeyboardState`, `MouseState` and `GamepadState` know nothing about Win32 or X11; the platform backends only translate OS events into that shared state.

Input is not just a snapshot of what is down right now, though. Gameplay also needs to know what changed.

**Edges are latches.** A button has a `down` flag plus `pressed` and `released` latches. If a key goes down and up between two frames, both latches remain set until the end of the next simulation step. If one frame produces several catch-up steps, only the first step sees the edge. Comparing two frames would lose the tap; leaving the latch set forever would repeat it.

That is also why I call `InputState::end_step()` after every simulation step rather than once after a whole batch. The OS may poll once per frame, but gameplay consumes input at the simulation rate. ([M3's action layer](003-flat-slice.md#the-action-layer-keeps-devices-out-of-the-game) builds on both halves: a press latch takes over aiming, the held flag fires.)

Here is one key's latches over two frames. In the first, W is tapped so quickly that it goes down and up before the frame's single poll, and the frame then runs two catch-up steps. In the second, W is held and the OS sends a repeat.

![One key's button latches over two frames: a tap inside one frame, and a held key with an OS repeat](images/m1-button-latches.png)

My first debug logger got this boundary wrong in a different way. Every `ButtonState` carried two `std::function` callbacks just to print presses and releases. It worked, but it made a data type behave like an event system. The M1 logger instead scans the input state at each simulation step and prints the latches it finds. The input types stay data-only, and the debug output follows the same one-step lifetime as gameplay.

I also decided to map physical key positions rather than characters. Win32 provides [Set-1 scan codes](https://learn.microsoft.com/en-us/windows/win32/inputdev/about-keyboard-input#scan-codes) plus an extended-key bit; xcb keycodes map to [evdev codes](https://docs.kernel.org/input/event-codes.html) by subtracting 8. For the keys M1 supports, the tables line up outside the extended keys: W is `0x11` on Win32 and 17 on evdev, Escape is 1, and Up is `E0 48` versus 103. That keeps the controls tied to key positions instead of keyboard layout.

## A window is more than a rectangle

`Window` keeps its OS state behind a private `Impl` held in a `cc::unique_ptr`. That hides Windows and xcb headers from the public interface, but the stable address matters too. On Win32, the window procedure stores an `Impl*` in `GWLP_USERDATA` (via [`SetWindowLongPtrW`](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setwindowlongptrw)) and needs that pointer to remain valid for the life of the window.

Windows adds two details that are easy to miss.

**[DPI](https://learn.microsoft.com/en-us/windows/win32/hidpi/high-dpi-desktop-application-development-on-windows) affects the client area.** I did not want Windows scaling the window behind the renderer's back, so the backend calls [`SetProcessDpiAwarenessContext`](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setprocessdpiawarenesscontext) with per-monitor awareness before creating the window. It then uses [`AdjustWindowRectExForDpi`](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-adjustwindowrectexfordpi) to size the outer window so the requested width and height describe the client area. After creation it checks the DPI of the window and resizes again if the window landed on a monitor with a different DPI. Otherwise a nominal 1280x720 client area can be scaled and look wrong.

![A 1280×720 client area at 150 % scaling: the outer window is 1302×776, with a 45 px title bar and top frame and an 11 px frame on the other sides](images/m1-dpi-client-area.png)

**System keys have their own messages.** Alt and F10 arrive as [`WM_SYSKEYDOWN`](https://learn.microsoft.com/en-us/windows/win32/inputdev/wm-syskeydown) and [`WM_SYSKEYUP`](https://learn.microsoft.com/en-us/windows/win32/inputdev/wm-syskeyup), not the ordinary key messages. The backend handles those too, but passes Alt+F4 to [`DefWindowProcW`](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-defwindowprocw) so Windows keeps its default close behavior.

I left the first Windows window deliberately fixed-size. The [window styles](https://learn.microsoft.com/en-us/windows/win32/winmsg/window-styles) `WS_THICKFRAME` and `WS_MAXIMIZEBOX` are stripped until the platform layer has proven itself. Resizing can come back once there is a swapchain that needs to respond to it.

X11 has its own surprises.

**Auto-repeat looks like release/press pairs.** Holding a key produces a `KeyRelease` immediately followed by a `KeyPress` with the same keycode and server timestamp. The xcb backend peeks at the next event and drops both, so the repeat never becomes a logical release/press cycle. The button latch would also ignore the second press while the key stayed down, but dropping the pair keeps the OS event stream from manufacturing a transition at all.

![Holding W on X11: the server sends KeyPress, then release/press pairs with matching timestamps, then a final KeyRelease; the pairs are dropped, so ButtonState sees one press and one release](images/m1-x11-repeat.png)

**Closing is a protocol.** An X11 window has to advertise `WM_DELETE_WINDOW` through [`WM_PROTOCOLS`](https://x.org/releases/X11R7.7/doc/xorg-docs/icccm/icccm.html#WM_PROTOCOLS_Property), as the ICCCM specifies. The window manager then sends a client message instead of killing the connection. The window test posts that same message deliberately, which means it exercises the close path a real close button uses rather than a special test-only shortcut.

Both backends also skip the first mouse-motion delta. Without that, the first event after focus returns can look like a huge jump from the origin. Win32 uses [`SetCapture`](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setcapture) while a mouse button is held; selecting button-press events in xcb gives the equivalent [implicit pointer grab](https://x.org/releases/X11R7.7/doc/xproto/x11protocol.html#events:ButtonPress). Focus loss releases held keyboard and mouse buttons so alt-tabbing cannot leave a key stuck down.

## One gamepad, without hot-plug notifications

I kept M1 to one gamepad: the first connected one. There is no device notification layer. When no pad is open, XInput probes its four slots and evdev rescans `/dev/input/event*` at most once per second. That limit matters on Windows because calling [`XInputGetState`](https://learn.microsoft.com/en-us/windows/win32/api/xinput/nf-xinput-xinputgetstate) on an empty slot is slow.

The interesting part is making the two backends produce the same state. Sticks end up in `[-1, 1]` with +y up, triggers in `[0, 1]`, and buttons use the same edge latches as the keyboard.

**The deadzone needs rescaling, not just clamping.** My first formula shrank the stick and added the deadzone radius along its direction, which made the output jump at the deadzone edge. The final formula rescales the length with `(min(len, 1) - deadzone) / (1 - deadzone)`. Inside the deadzone the result is zero, at full tilt it is one, and diagonal input is clamped to length one. XInput's [documented deadzones](https://learn.microsoft.com/en-us/windows/win32/xinput/getting-started-with-xinput#dead-zone), 7849/32767 for the left stick and 8689/32767 for the right, are reused on Linux so both backends feel the same.

![Stick length after the deadzone against stick length before it: the first formula jumps from 0 to 0.42 at the deadzone edge and grows past 1 on a diagonal; the final formula rises from 0 at the edge and is clamped to 1](images/m1-deadzone.png)

Unplugging has to preserve information too. `GamepadState::disconnect()` releases held buttons, zeroes sticks and triggers, and marks the pad disconnected. A polish pass briefly cleared the edges immediately after releasing the buttons, which erased the very release edge the unplug had just created. The reset now leaves those latches alone until the normal end-of-step cleanup.

evdev adds a few platform-specific rules. Stick Y is negated because evdev reports +y downward. On most pads the d-pad arrives as [`ABS_HAT0X` and `ABS_HAT0Y`](https://docs.kernel.org/input/event-codes.html#ev-abs) axes rather than buttons; some drivers report `BTN_DPAD_*` buttons instead, which M1 does not handle yet. If the kernel reports [`SYN_DROPPED`](https://docs.kernel.org/input/event-codes.html#ev-syn), the backend discards partial events until `SYN_REPORT` and then re-reads the full key and axis state with `EVIOCGKEY` and `EVIOCGABS` (the [evdev interface](https://docs.kernel.org/input/input.html#evdev)).

A device that cannot be opened with `EACCES` is logged once per path and then ignored. The game keeps running without a pad. The normalization math is unit-tested on both operating systems, but the device layer itself is not automated because CI has no gamepad. Stick direction, face-button naming, unplug/replug and the no-pad case remain manual checks.

## A clock that survives stalls

The fixed-step clock banks elapsed time and returns how many simulation steps are due. `alpha()` is the leftover fraction of a step, kept for rendering interpolation later (the pattern from Glenn Fiedler's [Fix Your Timestep!](https://gafferongames.com/post/fix_your_timestep/); [M3](003-flat-slice.md#the-play-field-travels-with-the-ship) is where it gets used). The simulation rate and display rate are separate; the current 120 Hz rate is a placeholder until M3 has gameplay worth measuring. (M3 kept it.)

A long stall must not turn into a long catch-up burst. `FixedStep` runs at most eight steps per advance and empties the bank when it hits that cap. A ten-second debugger break therefore produces eight steps, not 1,200. Keeping the remainder would preserve less than one visible step after the stall, so I drop it.

![Steps run in the frame after a stall, on log scales: without a cap the count grows with the stall, to 1,200 after ten seconds; FixedStep levels off at 8 once the stall passes 67 ms](images/m1-stall-cap.png)

The integrated loop polls the window and then the gamepad, advances the clock with the elapsed time since the previous frame, runs `game_step` and `input.end_step()` for each due step, and finally sleeps for the remaining fraction of a step.

![The main loop as a flowchart: check for close, poll the window and gamepad, advance the clock, run game_step and end_step for each due step, then sleep; notes mark what the first version did differently](images/m1-main-loop.png)

**My first integrated loop got three details wrong.** It passed time since startup to `FixedStep::advance()` instead of an elapsed delta, slept once per due simulation step, and called `end_step()` once after the whole batch. The fix uses `now - previous`, consumes edges per step, and sleeps once after the batch. None of those mistakes is dramatic in isolation, but together they break the relationship between the clock and the input state.

The sleep itself needs help on Windows. The default scheduler tick is about 15.6 ms, so a short sleep can take much longer than requested. A scoped `cc::scoped_scheduler_tick` asks the OS for a 1 ms tick (on Windows through [`timeBeginPeriod`](https://learn.microsoft.com/en-us/windows/win32/api/timeapi/nf-timeapi-timebeginperiod)) while the loop is alive. This is explicitly temporary: M2's vsync present is expected to pace the frame instead (and [it does](002-first-pixels.md#what-a-frame-is)).

Escape closes the window and the loop exits with code 0. Window-creation failure logs an error and returns 1; a missing or unparseable `--exit-after-steps` value returns 2. That flag exists so CI can run the game for a known number of simulation steps instead of waiting for a window close. The `game_runs` test uses 60 steps with a ten-second timeout and takes about 0.6 seconds locally.

The counter had one subtle bug of its own. It decremented and returned before running the step, so the last step never ran: `--exit-after-steps 60` completed only 59. Moving the decrement after the step fixed that.

## Embracing `clean-core`

One of the main reasons to develop a new engine is to familiarize myself with [Solidean](https://solidean.com)'s [shaped-core](https://github.com/solidean/shaped-core) libraries. Most of the standard library usage can be replaced with [clean-core](https://github.com/solidean/shaped-core/tree/main/libs/base/clean-core). I had a bit of standard library code, and this is a good opportunity to make the transition while it's relatively painless.

Most standard library uses had direct replacements that seem somewhat better behaved and more modern:
- `std::array` became `cc::fixed_array` (`cc::array` is a fixed-size *heap* array)
- `std::vector` became `cc::vector`
- `std::span` became `cc::span`
- `std::expected<T, std::string>` became `cc::result<T>`
- `std::unique_ptr` became `cc::unique_ptr` (verified to work with the [pimpl idiom](https://en.cppreference.com/w/cpp/language/pimpl))

etc.

There were a couple of standard library uses that still remain:
- `<bit>` for `std::has_single_bit`
- `<cstdint>` for `int32_t` etc.
- `<cstddef>` for `std::byte`, `std::max_align_t`
- `<cstdlib>` for `free`
- `<cstring>` for `std::strerror`
- `<cerrno>` for POSIX error codes
- `<cmath>` for basic math operations
- `<algorithm>` for `std::min`
- `<memory>` for uninitialized-memory operations
- `<new>`
- `<type_traits>`
- `<filesystem>`
- `<utility>` for `std::move`, `std::forward`

Already some of the actual algorithm use turned out to be more straightforward when using this library - it has convenient string conversion methods, the `result` type is easier to work with than `std::expected` and the error messages generally guide towards a good outcome. 

The transition also highlighted a couple of small issues and gotchas:
- the string conversion to utf-16 does not result in a NUL-terminated string which led CreateWindowExW to read past its end. Easily fixed by adding a terminator, as mentioned in the docs.
- `cc::span` has no deduction guide for containers, so `cc::span(buffer)` in the `requires` clause of `create_arena` quietly removed the overload, and both arena tests stopped compiling.
- `cc::vector::reserve(256)` leaves the size at zero, unlike the `std::vector<Foo>(256)` it replaced. The arena test then handed the arena zero bytes, its capacity check passed as `0 == 0`, and the next allocation returned `nullptr` and crashed.
- A default-constructed `cc::result` is an *error*, whereas a default-constructed `std::expected` holds a value. My `--exit-after-steps` parser used `return {};` to mean "not this flag", so every run exited with code 2.

None of these took long to fix, but none of them were caught by just swapping the type names either: each one is a difference in defaults that looks identical at the call site. Overall the cost of the transition was small, and in return we were able to make use of a much more streamlined development experience. 

## The platform tax shows up in CI

The Windows lane managed to go red without a code change. GitHub is moving the `windows-2025` [runner image](https://github.com/actions/runner-images) label from a VS 2022 image to a VS 2026 image, so the same label can draw either one. The VS 2026 image defaults to MSVC 14.52, whose STL rejects the runner's Clang 20.1.8 with `STL1000`.

I fixed that by selecting the VS 2022 toolset explicitly with [`vcvars64.bat -vcvars_ver=14.44`](https://learn.microsoft.com/en-us/cpp/build/building-on-the-command-line#vcvarsall-syntax). Both images have it, and it accepts Clang 19 and newer. If it disappears, the setup step now fails with a clear message instead of failing later during configuration. The lesson is that a versioned runner label is not a fixed image: pin the toolchain you depend on, not just the label.

The lane timings show the same platform difference from another angle. In the latest green run, the Windows lane took about 100 seconds against about 50 seconds for the plain Linux lane, even though both runners have four cores. Before the build starts, Windows spends about 48 seconds against about 21 seconds on Linux; configuration alone is 16 seconds against 5 seconds. CMake's compiler checks launch many short processes, and process creation is much slower on Windows.

Removing `choco install ninja` saved another twelve seconds because Ninja was already installed and Visual Studio also puts its own copy on `PATH`. Compiled-object caching with [sccache](https://github.com/mozilla/sccache) or [ccache](https://ccache.dev/) is not in place yet. It is worth revisiting if build time starts to hurt.

## Where M1 ends

M1 ends with a native window on both platforms, one shared input state, keyboard and mouse translation, one polled gamepad, and a fixed-step main loop that exits cleanly. The clock, input math and window behavior have automated tests; the smoke test runs the real loop for a known number of steps.

I still have a black window. [M2](002-first-pixels.md) gives it a Vulkan swapchain and the first triangle, which is the point where all of this platform work finally becomes visible.
