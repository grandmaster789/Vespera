# Building Vespera

What each platform needs installed, why, and the versions it is known to work with.
"Known good" means the versions on the development machine and in CI as of 2026-11-30;
older or newer ones may work too, but these are the ones that were actually run.

## Every platform

| Tool | Why | Notes |
|---|---|---|
| Git, with submodules | shaped-core is a submodule in `extern/shaped-core` | `git clone --recursive ...`, or `git submodule update --init --recursive` afterwards |
| CMake 3.28 or newer | the build | `CMakePresets.json` uses preset version 8 |
| Ninja | the presets' generator | |
| Clang 19 or newer | shaped-core fails deep in clean-core's headers with older Clang; configure stops with a clear message | Windows uses `clang-cl`; Clang 23 works too, see [Arch Linux](#arch-linux) |
| `uv` | `sc_add_shader_package` runs shaped-core's shader package generator through `uv` at build time | `uv` downloads its own Python (3.14+), so the system Python doesn't matter |
| Vulkan headers and loader | sg's Vulkan backend; without them configure stops (sg itself would only skip the backend with a status message) | per platform below |

### Once per checkout: SQLite

```
uv run extern/shaped-core/extern/sqlite/fetch-sqlite.py
```

- Downloads the SQLite amalgamation pinned by shaped-core (3.53.3) into shaped-core's gitignored
  `extern/sqlite/.install`, checked against the SHA3-256 sqlite.org publishes.
- Why: sg's shader cache (blob-cache) stores compiled shaders in SQLite. Without it every start
  compiles the shaders again and logs "cache degraded to always-miss".
- The cache lives in `%LOCALAPPDATA%\shaped-core\blob-cache.db` on Windows and
  `~/.cache/shaped-core/blob-cache.db` on Linux. Deleting it is always safe.
- Re-run after updating the shaped-core submodule; it does nothing when the pin is unchanged.
- An existing build directory picks SQLite up at its next configure.

## Windows

| Tool | Why | Known good (dev machine) | Known good (CI, `windows-2025`) |
|---|---|---|---|
| Visual Studio with the C++ workload | MSVC STL, Windows SDK, and the developer environment shaped-core's `ConfigureEnvironment` checks for | VS 2026 Insiders (18), MSVC tools 14.52.37025, Windows SDK 10.0.26100.0 | VS 2022 toolset 14.44 (`vcvars64 -vcvars_ver=14.44`) |
| LLVM (`clang-cl`) | the compiler | LLVM 22.1.0, `C:\Program Files\LLVM` | the runner's LLVM 20 |
| Ninja | generator | 1.13.2 (Chocolatey) | runner's |
| CMake | | 4.3.2 | runner's |
| LunarG Vulkan SDK | Vulkan headers, loader, validation layers | 1.4.341.1, `C:\VulkanSDK\1.4.341.1` | 1.4.363.1 (shaped-core's pin), installed by `ci.yml` |
| `uv` | shader package generator | 0.13.10, `winget install astral-sh.uv` | `astral-sh/setup-uv@v6` |
| GPU driver with Vulkan 1.3 and `VK_EXT_descriptor_buffer` | sg's device floor | NVIDIA RTX 3070 Ti Laptop | none: GPU tests skip (exit code 77) |

- **Configure from a VS developer shell** ("Developer PowerShell for VS"). shaped-core's `ConfigureEnvironment` records which
  environment a build directory was configured in and warns when a later configure comes from another one; mixing shells
  (for example CLion's and a terminal's) on one build directory is what it guards against.
- **VS 2026's default STL (MSVC 14.52) refuses Clang older than 22.** With LLVM 22 locally that's fine; CI pins the
  VS 2022 toolset (14.44) because the runner's LLVM is 20.
- The GPU driver's headless present is not needed: this NVIDIA driver doesn't offer `VK_EXT_headless_surface`, so GPU
  tests render into an offscreen texture.

## Linux

| Package / tool | Why | Known good (WSL, Ubuntu 24.04.4) | Known good (CI, Ubuntu 26.04 x64) |
|---|---|---|---|
| `clang-21` | compiler; Ubuntu 24.04's default `clang` is 18, too old | 21.1.8 from apt.llvm.org | runner's `clang-21` |
| `cmake`, `ninja-build` | build | 3.28.3, 1.11.1 | runner's |
| `pkgconf`, `libxcb1-dev` | the xcb window (found through pkg-config) | 1.8.1, 1.15 | archive |
| `libasound2-dev` | ALSA, for audio output (found through pkg-config) | 1.2.11 | archive |
| `xvfb` | a display for tests that open a window (`xvfb-run -a ctest ...`) | 21.1.12 | archive |
| `libvulkan-dev` | Vulkan loader | 1.4.313 (LunarG repo) | archive |
| `vulkan-headers` | Vulkan headers — **only needed with LunarG's repo**, which splits them out of `libvulkan-dev`; Ubuntu's own `libvulkan-dev` includes them | 1.4.313 (LunarG repo) | not installed (not needed) |
| `vulkan-validationlayers` | what debug builds enable | 1.4.313 (LunarG repo) | 1.4.341 |
| `mesa-vulkan-drivers` | lavapipe, the software Vulkan device the GPU tests run on | **25.2.8: broken, see below** | 26.0.8 (LLVM 21.1.8): works |
| `vulkan-tools` | `vulkaninfo`, to see what the device offers | 1.4.313 | archive |
| `uv` | shader package generator | 0.13.10 | `astral-sh/setup-uv@v6` |
| `valgrind`, `gdb` | debugging only, not needed to build | 3.22.0, 15.1 | — |

Setup on Ubuntu 24.04 as it was done in WSL:

```
# clang-21: apt.llvm.org (https://apt.llvm.org), then
sudo apt install clang-21

# LunarG's Vulkan repository (https://packages.lunarg.com), then
sudo apt install libvulkan-dev vulkan-headers vulkan-tools vulkan-validationlayers

sudo apt install ninja-build pkgconf libxcb1-dev libasound2-dev xvfb mesa-vulkan-drivers

# uv: Astral's installer, or
pipx install uv
```

- **Ubuntu 24.04's own `libvulkan-dev` (1.3.275) is too old for sg.** The build fails in `vulkan_raytracing_functions.hh`
  with `unknown type name 'PFN_vkGetPartitionedAccelerationStructuresBuildSizesNV'` and similar `...NV`/`...KHR`
  names. Use LunarG's packages as above: `/usr/include/vulkan/vulkan_core.h` should report a `VK_HEADER_VERSION` of
  313 or newer. After switching, delete the build directory's `CMakeCache.txt` so `find_package(Vulkan)` looks again.
- **`uv` must be on the PATH the build itself sees.** An IDE building through WSL (CLion's WSL toolchain) runs a
  non-interactive shell, which doesn't read `~/.bashrc`, so a `uv` in `~/.local/bin` fails the shader-package step with
  `/bin/sh: 1: uv: not found`. The Windows `uv.exe` on the inherited PATH doesn't count. Installing into
  `/usr/local/bin` avoids it:
  `curl -LsSf https://astral.sh/uv/install.sh | sudo env UV_INSTALL_DIR=/usr/local/bin UV_NO_MODIFY_PATH=1 sh`.
- **Selecting clang-21 when the default `clang` is older:** a git-ignored `CMakeUserPresets.json` with a preset that
  inherits `linux-clang` and sets `CMAKE_C_COMPILER=clang-21` / `CMAKE_CXX_COMPILER=clang++-21`. The development
  machine uses one named `linux-clang-21`.
- **Mesa 25.2.8's lavapipe corrupts its own heap** (Valgrind: a lavapipe worker thread writes before a block lavapipe
  allocated in `vkCreateDevice`). With validation on, the first submit crashes or hangs; without it, the process
  aborts at exit most of the time. Mesa 26.0.8 doesn't. Details: the Task 2 findings in
  `docs/superpowers/plans/2026-11-30-m2-first-pixels.md`. Until WSL has a newer Mesa (for example the kisak-mesa PPA),
  Linux GPU runs there are not trustworthy; building and the non-GPU tests are fine.
- sg's Vulkan backend probes for window-system headers at configure time; it needs `xcb/xcb.h` (from `libxcb1-dev`)
  for Vespera's window. Missing headers show up as a failed swapchain at runtime, not as a build error.

### Arch Linux

Known good as of 2026-12-17 on an Arch-based (Omarchy) desktop with a real GPU: both Linux presets build, and all
tests pass on RADV and on lavapipe, with `VESPERA_REQUIRE_GPU=1`.

| Package | Why | Known good |
|---|---|---|
| `clang` | compiler; Arch's default is new enough, so no `clang-21` override preset is needed | 23.1.5 |
| `cmake`, `ninja` | build | 4.5.1, 1.13.2 |
| `pkgconf`, `libxcb` | the xcb window; `libxcb` ships its headers, there is no separate `-dev` package | 3.0.11, 1.17.0 |
| `alsa-lib` | audio output; ships its headers | — |
| `pipewire-alsa` | only if ALSA's `default` device doesn't reach PipeWire (no sound, or `snd_pcm_open` fails) | — |
| `vulkan-icd-loader` | Vulkan loader | 1.4.363 |
| `vulkan-headers` | Vulkan headers; **not pulled in by the loader**, and without them configure stops with the "built without its Vulkan backend" message | 1.4.363 |
| `vulkan-validation-layers` | what debug builds enable | 1.4.363.1 |
| `vulkan-swrast` | lavapipe, the software Vulkan device CI runs on | Mesa 26.3.1 |
| `vulkan-radeon` (or your GPU's Mesa/vendor driver) | the hardware device | Mesa 26.3.1 |
| `vulkan-tools` | `vulkaninfo` | 1.4.363 |
| `uv` | shader package generator; the Arch package installs to `/usr/bin`, so the build's PATH always sees it | 0.13.12 |
| `xorg-server-xvfb` | only for running tests without a display; not needed from a desktop session | — |

```
sudo pacman -S --needed clang cmake ninja pkgconf libxcb alsa-lib uv \
    vulkan-icd-loader vulkan-headers vulkan-validation-layers vulkan-tools vulkan-swrast
```

- **From a Wayland desktop no `xvfb-run` is needed.** The window is xcb, so it opens through XWayland on `$DISPLAY`;
  plain `ctest --preset <name>` runs every test.
- **Picking a device.** sg picks the device (on the machine above, the discrete R9700 over the iGPU and llvmpipe). To
  run the tests on lavapipe the way CI does, restrict the loader to its ICD:
  `VK_DRIVER_FILES=/usr/share/vulkan/icd.d/lvp_icd.json ctest --preset <name>`.
- **"Cannot open input device /dev/input/eventN: Permission denied"** at startup is expected: the gamepad backend tries
  every evdev node, and keyboards and mice are only readable by the `input` group. Don't add yourself to `input` for
  this: systemd's `70-uaccess.rules` tags joysticks `uaccess`, so the logged-in user can read a gamepad once it's
  plugged in.

#### Clang 23

CI builds with Clang 21; Clang 23 (Arch's default) also builds both presets, with these differences:

- **shaped-core gets new warnings**, all inside `extern/shaped-core`: `-Wunused-result` (ignored `[[nodiscard]]`
  returns, mostly `remove_back()` in shaped-graphics-language and babel-data), `-Wswitch` and `-Wdangling-else`.
  They don't fail the build because shaped-core is added with `SYSTEM` and isn't under Vespera's warnings-as-errors.
  They are upstream's to fix; don't silence them from Vespera's CMake.
- **Vespera's own code is warning-free under Clang 23** with `-Wall -Wextra -Wpedantic` as errors. Because CI only runs
  Clang 21, a warning that is new in 23 would fail a local build here while CI stays green; build locally before
  pushing, or for a one-off configure use `cmake --compile-no-warning-as-error`.

## Presets

| Preset | Platform | Notes |
|---|---|---|
| `win-clang` | Windows | Release, `clang-cl` |
| `win-clang-debug` | Windows | Debug, `clang-cl`: Vulkan validation layers and `CC_ASSERT`s on; not built in CI |
| `linux-clang` | Linux | Release, `clang`/`clang++` (CI passes `clang-21`) |
| `linux-clang-debug` | Linux | Debug: Vulkan validation layers and `CC_ASSERT`s on; not built in CI |
| `linux-clang-asan` | Linux | Debug + AddressSanitizer + UBSan, mimalloc off |

- Release builds run the game (and `game_runs`) without Vulkan validation layers and with `CC_ASSERT` compiled out;
  the `tests/render/` tests enable validation themselves in every build type.

```
cmake --preset <name>
cmake --build --preset <name>
ctest --preset <name>          # on Linux without a display: xvfb-run -a ctest --preset <name>
```

## Exit code 77 and `VESPERA_REQUIRE_GPU`

Implemented in `game/vespera/main.cpp` and `tests/render/test_passes.cpp`; CTest registers 77 as the skip code for
`game_runs` and every `tests/render/` test.

- The game or a GPU test returns 77 when creating the Vulkan context fails, and CTest reports that as skipped.
  Any context-creation failure counts, not only "no usable device", so on a machine that has a GPU a skipped GPU
  test is worth a look.
- With `VESPERA_REQUIRE_GPU=1` in the environment, that failure returns 1 instead. The Linux CI lanes set it, so a
  lavapipe that loses sg's device floor turns CI red rather than skipping every GPU test. The Windows lane doesn't:
  its runner has no Vulkan driver, so its GPU tests always skip.
