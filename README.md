# Vespera

A custom game engine built for high-performance VR, with a game built on top of it: neon wireframe on-rails shooter built for the Steam Frame
Some goals of the project:
- High performance with strict comfort thresholds (90Hz stable framerate)
- All C++ code is hand-written, with very few dependencies
- Cross-platform for windows and linux

Build instructions:
- Clone with submodules: `git clone --recursive https://github.com/grandmaster789/vespera`, or `git submodule update --init --recursive` afterwards.
- Install the tools for your platform: Clang 19+, CMake, Ninja, `uv` and the Vulkan SDK/packages. [docs/building.md](docs/building.md) lists exactly what, why, and the versions known to work, per platform.
- Once per checkout: `uv run extern/shaped-core/extern/sqlite/fetch-sqlite.py`
- Windows: configure from a VS developer shell; shaped-core's `ConfigureEnvironment` checks for it.
- Presets: `win-clang`, `win-clang-debug`, `linux-clang`, `linux-clang-debug`, `linux-clang-asan`. `win-clang` and `linux-clang` are Release builds; see [docs/building.md](docs/building.md#presets).
- Build and test: `cmake --preset <name> && cmake --build --preset <name> && ctest --preset <name>`
