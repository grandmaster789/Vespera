cmake_minimum_required(VERSION 3.28)

# shaped-core's guard for the Windows developer environment. It has to run before
# project() detects the compilers: it records which VS environment this build
# directory was configured in, and refuses a later configure from a different one.
# A mixed configure can pair cached and re-detected tools and hang the build.
# On Linux it does nothing.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/extern/shaped-core/tools/cmake/ConfigureEnvironment.cmake")
    include("${CMAKE_CURRENT_SOURCE_DIR}/extern/shaped-core/tools/cmake/ConfigureEnvironment.cmake")
endif()

project(Vespera
        VERSION 0.1.0
        DESCRIPTION "Game engine + VR vertical bullet-hell"
        LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

# Shared settings for every Vespera target. Warnings are errors; locally you can
# opt out for one configure with `cmake --compile-no-warning-as-error`.
function(vespera_target_defaults target)
    if(CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
        target_compile_options(${target} PRIVATE /W4 -Wpedantic)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    set_target_properties(${target} PROPERTIES COMPILE_WARNING_AS_ERROR ON)
endfunction()

if(PROJECT_IS_TOP_LEVEL)
    set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
    enable_testing()

    # shaped-core, pinned as a git submodule. It must be added before any Vespera
    # target exists.
    #   SC_LIBRARIES     only these libraries (and what they depend on) get configured;
    #                    later milestones add to the list
    #   EXCLUDE_FROM_ALL build only what Vespera links, not shaped-core's tools
    #   SYSTEM           its headers can't trip Vespera's warnings-as-errors
    # shaped-core needs Clang 19 or newer (it builds and tests with 21). Older Clang
    # fails deep inside clean-core's headers, so stop here with a clear message.
    if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 19)
        message(FATAL_ERROR
            "Clang ${CMAKE_CXX_COMPILER_VERSION} is too old for shaped-core; it needs 19 or newer.\n"
            "Pick a newer one: cmake --preset <name> --fresh -DCMAKE_C_COMPILER=clang-21 -DCMAKE_CXX_COMPILER=clang++-21")
    endif()

    if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/extern/shaped-core/CMakeLists.txt")
        message(FATAL_ERROR
            "extern/shaped-core is empty: the repository was cloned without its submodules.\n"
            "Run: git submodule update --init --recursive")
    endif()
    #   shaped-rendering brings sg, the shader library, SGL and Dear ImGui
    #   SC_BUILD_TOOLS   builds the `sgl` tool, which sc_add_shader_package runs at build time
    #                    (EXCLUDE_FROM_ALL still keeps the other tools out of the build)
    set(SC_LIBRARIES "clean-core;typed-geometry;shaped-rendering")
    set(SC_BUILD_TOOLS ON)
    add_subdirectory(extern/shaped-core EXCLUDE_FROM_ALL SYSTEM)

    # sg adds its Vulkan backend only when find_package(Vulkan) succeeds, and says so with a
    # status message alone. Vespera renders through Vulkan, so a missing SDK stops here.
    if(NOT TARGET shaped-graphics-vulkan)
        message(FATAL_ERROR
            "shaped-core built without its Vulkan backend: the Vulkan SDK (headers and loader) was not found.\n"
            "Windows: install the LunarG Vulkan SDK. Linux: sudo apt install libvulkan-dev")
    endif()

    # The engine: everything reusable across games lives in src/.
    add_library(vespera_engine)

    file(GLOB_RECURSE VesperaEngineSources CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/*.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/*.inl"
    )
    # Each OS compiles only its own backend under src/platform/<os>/.
    if(CMAKE_SYSTEM_NAME STREQUAL "Windows")
        list(FILTER VesperaEngineSources EXCLUDE REGEX "/src/platform/linux/")
    else()
        list(FILTER VesperaEngineSources EXCLUDE REGEX "/src/platform/windows/")
    endif()

    target_sources(vespera_engine PRIVATE ${VesperaEngineSources})
    target_include_directories(vespera_engine PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(vespera_engine PUBLIC clean-core typed-geometry shaped-rendering shaped-graphics-vulkan)

    if(CMAKE_SYSTEM_NAME STREQUAL "Windows")
        # xinput.lib is XInput 1.4, which ships with Windows 8 and later.
        # ole32: COM, for WASAPI. avrt: MMCSS, the audio thread's priority.
        target_link_libraries(vespera_engine PRIVATE xinput ole32 avrt)
        # The WASAPI headers use __uuidof, a language extension that -Wpedantic flags.
        set_source_files_properties(
            "${CMAKE_CURRENT_SOURCE_DIR}/src/platform/windows/audio_output_windows.cpp"
            PROPERTIES COMPILE_OPTIONS "-Wno-language-extension-token"
        )
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        find_package(PkgConfig REQUIRED)
        pkg_check_modules(XCB REQUIRED IMPORTED_TARGET xcb)
        # alsa: audio output (libasound2-dev on Ubuntu, alsa-lib on Arch).
        pkg_check_modules(ALSA REQUIRED IMPORTED_TARGET alsa)
        target_link_libraries(vespera_engine PRIVATE PkgConfig::XCB PkgConfig::ALSA)
    endif()

    vespera_target_defaults(vespera_engine)

    # SGL shaders: typed C++ is generated at build time (sgl tool, through uv); SPIR-V is compiled at runtime by slib.
    # Gives vespera::shaders::package() and vespera::shaders::<file>::pipeline, in <vespera_shaders.hh>.
    # The generated header is PRIVATE to vespera_engine; code outside it registers the package through
    # vespera::render::add_shader_packages.
    sc_add_shader_package(
        TARGET     vespera_engine
        NAME       vespera_shaders
        NAMESPACE  vespera::shaders
        SOURCE_DIR src/render/shaders
        LANGUAGE   sgl
        SHADERS    lines.sgl:* bullets.sgl:*
    )
    # The generated .cc is shaped-core's code, written in its style: designated initializers that leave fields out.
    # It is compiled as part of vespera_engine, so it inherits Vespera's warnings-as-errors; exempt it from that one.
    # (The path is the one ShaderPackage.cmake generates into.)
    set_source_files_properties(
        "${CMAKE_CURRENT_BINARY_DIR}/shader-packages/vespera_engine/vespera_shaders.cc"
        PROPERTIES COMPILE_OPTIONS "-Wno-missing-designated-field-initializers"
    )

    # The game. A future game gets its own game/<name>/ and executable.
    # Everything but main.cpp is the vespera_game library, so tests under tests/game/ can link it.
    # Its headers are included as "vespera/<file>.h".
    add_library(vespera_game STATIC)

    file(GLOB_RECURSE VesperaGameSources CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/game/vespera/*.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/game/vespera/*.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/game/vespera/*.inl"
    )
    list(FILTER VesperaGameSources EXCLUDE REGEX "/game/vespera/main\\.cpp$")

    target_sources(vespera_game PRIVATE ${VesperaGameSources})
    target_include_directories(vespera_game PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/game)
    target_link_libraries(vespera_game PUBLIC vespera_engine)
    vespera_target_defaults(vespera_game)

    add_executable(vespera "${CMAKE_CURRENT_SOURCE_DIR}/game/vespera/main.cpp")
    target_link_libraries(vespera PRIVATE vespera_game)
    # project(VERSION) is the single source of the version string.
    target_compile_definitions(vespera PRIVATE VESPERA_VERSION="${PROJECT_VERSION}")
    vespera_target_defaults(vespera)

    # Tests that create a Vulkan context.
    # - The loader normally unloads the driver at vkDestroyInstance. LeakSanitizer scans at exit, so it then reports
    #   whatever the driver's unmapped memory still pointed to, with every frame "<unknown module>" (lavapipe's shader
    #   threads, once the triangle runs shaders). Keeping the driver loaded keeps those pointers visible.
    # - tests/lsan.supp: the one allocation that was reported before that (see the file).
    set(VesperaGpuTestEnvironment
        "VK_LOADER_DISABLE_DYNAMIC_LIBRARY_UNLOADING=1"
        "LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/tests/lsan.supp:print_suppressions=0")

    # Smoke test: the game starts, runs a few steps and exits cleanly.
    # The timeout makes a loop that never exits fail instead of hanging CI.
    add_test(NAME game_runs COMMAND vespera --exit-after-steps 60)
    # 77 = no usable Vulkan device (Windows CI has no driver); CTest reports it as skipped.
    # Timeout: ASan builds get 60 s; M3 measured 8.3 s on the ASan lane (x64 lavapipe), and ARM64 lavapipe took
    # about 14 s on 2026-12-20. Other builds keep 30 s, so a hang fails fast.
    if(CMAKE_CXX_FLAGS MATCHES "-fsanitize=[^ ]*address")
        set(VesperaGameRunsTimeout 60)
    else()
        set(VesperaGameRunsTimeout 30)
    endif()
    set_tests_properties(game_runs PROPERTIES
        TIMEOUT ${VesperaGameRunsTimeout}
        SKIP_RETURN_CODE 77
        ENVIRONMENT "${VesperaGpuTestEnvironment}"
    )

    # Unit tests: each tests/<dir>/<name>.cpp is its own executable named
    # <dir>_<name> (e.g. tests/core/test_logger.cpp -> core_test_logger).
    file(GLOB_RECURSE VesperaUnitTestSources CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp"
    )
    list(FILTER VesperaUnitTestSources EXCLUDE REGEX "/tests/death/")

    foreach(source IN LISTS VesperaUnitTestSources)
        file(RELATIVE_PATH name ${CMAKE_CURRENT_SOURCE_DIR}/tests ${source})
        string(REGEX REPLACE "\\.cpp$" "" name ${name})
        string(REPLACE "/" "_" name ${name})

        add_executable(${name} ${source})
        target_link_libraries(${name} PRIVATE vespera_engine)
        if(name MATCHES "^game_")
            target_link_libraries(${name} PRIVATE vespera_game)
        endif()
        vespera_target_defaults(${name})
        add_test(NAME ${name} COMMAND ${name})

        # GPU tests (tests/render/): 77 = no usable Vulkan device, reported as skipped.
        if(name MATCHES "^render_")
            set_tests_properties(${name} PROPERTIES
                TIMEOUT 30
                SKIP_RETURN_CODE 77
                ENVIRONMENT "${VesperaGpuTestEnvironment}"
            )
        endif()

        # Audio device test: 77 = no audio device (CI runners have none), reported as skipped.
        # tests/lsan.supp: opening ALSA's default device through PipeWire's plugin leaks about 21 KB each time,
        # also in a program without any Vespera code; the file suppresses only PipeWire's libraries.
        if(name STREQUAL "platform_test_audio_output")
            set_tests_properties(${name} PROPERTIES
                TIMEOUT 30
                SKIP_RETURN_CODE 77
                ENVIRONMENT "LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/tests/lsan.supp:print_suppressions=0"
            )
        endif()
    endforeach()

    # Death tests: each tests/death/<name>.cpp is its own executable that must
    # die from a failed assert/check (see cmake/death_test.cmake).
    file(GLOB VesperaDeathTestSources CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/death/*.cpp"
    )
    foreach(source IN LISTS VesperaDeathTestSources)
        get_filename_component(name ${source} NAME_WE)

        add_executable(death_${name} ${source})
        target_link_libraries(death_${name} PRIVATE vespera_engine)
        vespera_target_defaults(death_${name})

        add_test(
            NAME death_${name}
            COMMAND ${CMAKE_COMMAND}
                -DEXE=$<TARGET_FILE:death_${name}>
                -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/death_test.cmake
        )

    endforeach()
endif()

