# Gears of War 2, Windows build.
#
# The recompiled game code in generated/ is produced from your own default.xex by
# `rexglue codegen` and is not part of this repository. scripts/build.ps1 does the whole sequence.

cmake_minimum_required(VERSION 3.25)
project(gow2 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Written by `rexglue codegen`.
include(generated/rexglue.cmake)

set(GOW2_SOURCES
    src/main.cpp
    src/gow2_coalesced.cpp
    src/gow2_sha_table.cpp
    src/gow2_gpu_pick.cpp
    src/gow2_mouse_aim.cpp
    src/gow2_xam_input_guard.cpp
    src/gow2_utf8_guard.cpp
    src/gow2_crash_watch.cpp
    src/gow2_game_patches.cpp
    src/gow2_machine_xuid.cpp
    src/gow2_save_dir.cpp
    src/gow2_save_dir_setting.cpp
    src/gow2_script_patches.cpp
    src/gow2_script_patch_table.cpp
    src/gow2_script_patch_survival.cpp
    src/gow2_script_patch_body_table.cpp
    src/gow2_script_patch_hook.cpp
    src/gow2_script_patch_stack.cpp
    src/gow2_coop_census.cpp
    src/gow2_coop_scenes.cpp
    src/gow2_coop_leash_plan.cpp
    src/gow2_coop_leash.cpp
    src/gow2_test_input.cpp
    src/gow2_test_input_hook.cpp
    # Stage 2 test tooling (d-tools): dev only, every piece off unless its gow2_dev_* setting is set.
    src/gow2_engine_tick_hook.cpp
    src/gow2_dev_commands.cpp
    src/gow2_dev_guest_calls.cpp
    src/gow2_dev_commands_hook.cpp
    src/gow2_dev_host_verbs.cpp
    src/gow2_dev_map_change.cpp
    src/gow2_dev_cheats.cpp
    src/gow2_dev_cheats_table.cpp
    # In-game PC Options menu (src/gow2_options_*), its saving, actions and the settings it adds.
    src/gow2_toml_edit.cpp
    src/gow2_options_catalog.cpp
    src/gow2_options_model.cpp
    src/gow2_options_input.cpp
    src/gow2_options_values.cpp
    src/gow2_options_values_text.cpp
    src/gow2_options_actions.cpp
    src/gow2_host_line.cpp
    src/gow2_options_overlay.cpp
    src/gow2_host_ui.cpp
    src/gow2_fps_cap.cpp
    src/gow2_audio_volume.cpp
    src/gow2_prompt_scan.cpp
    src/gow2_keycaps.cpp
    src/gow2_keycap_compose.cpp
    src/gow2_key_names.cpp
    src/gow2_native_bindings.cpp
    src/gow2_native_keys.cpp
    src/gow2_skip_cutscene.cpp
    src/gow2_widescreen.cpp
    src/gow2_toast.cpp
    src/gow2_perf_hud.cpp
    src/gow2_stall_sampler.cpp
    src/gow2_atlas_image.cpp
    src/gow2_prompt_swap.cpp
)

# The exe icon. CMake already turns on RC for clang on Windows; enable_language makes it explicit.
# The .rc names the .ico by path, so OBJECT_DEPENDS rebuilds the resource when the icon changes.
if(WIN32)
    enable_language(RC)
    list(APPEND GOW2_SOURCES src/gow2.rc)
    set_source_files_properties(src/gow2.rc PROPERTIES
        OBJECT_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/assets/icon/gow2.ico)
endif()

# The XamInput, UTF-8 and crash guards patch Windows internals; on Linux the SDK serializes input
# itself (patch 0026) and linux/gow2_linux_glue.cpp supplies the symbols gow2_app.h expects.
if(NOT WIN32)
    list(REMOVE_ITEM GOW2_SOURCES
        src/gow2_xam_input_guard.cpp
        src/gow2_utf8_guard.cpp
        src/gow2_crash_watch.cpp)
    list(APPEND GOW2_SOURCES linux/gow2_linux_glue.cpp)
endif()

add_executable(gow2 WIN32 ${GOW2_SOURCES})

rexglue_setup_target(gow2 GPU_PLUGINS xenos)

# The executable finds librexruntime.so through its $ORIGIN rpath, so it ships next to it.
if(NOT WIN32)
    find_library(GOW2_REXRUNTIME rexruntime PATHS ${CMAKE_PREFIX_PATH} PATH_SUFFIXES lib NO_DEFAULT_PATH REQUIRED)
    add_custom_command(TARGET gow2 POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${GOW2_REXRUNTIME} $<TARGET_FILE_DIR:gow2>)
endif()

# Shown in the PC Options menu; scripts/package.ps1 names the release zip with the same version.
set(GOW2_VERSION "0.2.1" CACHE STRING "Port version shown in game")
target_compile_definitions(gow2 PRIVATE GOW2_VERSION="${GOW2_VERSION}")
# The menu offers DLSS only with a runtime built with NVIDIA's SDK (scripts/build-sdk.ps1 without -NoDlss).
if(EXISTS "${GOW2_SDK_DIR}/nvngx_dlss.dll")
    target_compile_definitions(gow2 PRIVATE GOW2_DLSS_RUNTIME=1)
endif()

# Host-side test of the script patcher on synthetic guest memory (no game data). Not part of the
# default build: cmake --build <dir> --target gow2_script_patch_test, then run the exe.
add_executable(gow2_script_patch_test EXCLUDE_FROM_ALL
    tools/tests/script_patch_core_test.cpp
    src/gow2_script_patch_stack.cpp
    src/gow2_script_patches.cpp
    src/gow2_script_patch_table.cpp
    src/gow2_script_patch_body_table.cpp
)
target_include_directories(gow2_script_patch_test PRIVATE src)

# Host-side test of the Stage 2 survival rows (group A) on synthetic guest memory. Not part of the
# default build: cmake --build <dir> --target gow2_script_patch_survival_test, then run the exe.
add_executable(gow2_script_patch_survival_test EXCLUDE_FROM_ALL
    tools/tests/script_patch_survival_test.cpp
    src/gow2_script_patches.cpp
    src/gow2_script_patch_table.cpp
    src/gow2_script_patch_survival.cpp
)
target_include_directories(gow2_script_patch_survival_test PRIVATE src)

# Host-side test of the focus-free test input parser and XINPUT_STATE merge.
add_executable(gow2_test_input_test EXCLUDE_FROM_ALL
    tools/tests/test_input_core_test.cpp
    src/gow2_test_input.cpp
)
target_include_directories(gow2_test_input_test PRIVATE src)

# Host-side test of the gow2_save_dir logic on temporary folders (no game data, no SDK). Not part
# of the default build: cmake --build <dir> --target gow2_save_dir_test, then run the exe.
add_executable(gow2_save_dir_test EXCLUDE_FROM_ALL
    tools/tests/save_dir_test.cpp
    src/gow2_save_dir.cpp
    src/gow2_machine_xuid.cpp
)
target_include_directories(gow2_save_dir_test PRIVATE src)

# Host-side test of the dev command parser, command file reader and guest object walkers on
# synthetic guest memory (no game data, no SDK).
add_executable(gow2_dev_commands_test EXCLUDE_FROM_ALL
    tools/tests/dev_commands_core_test.cpp
    src/gow2_dev_commands.cpp
)
target_include_directories(gow2_dev_commands_test PRIVATE src)

# Host-side test of the co-op leash planner on synthetic data (no game data, no SDK).
add_executable(gow2_coop_leash_test EXCLUDE_FROM_ALL
    tools/tests/coop_leash_test.cpp
    src/gow2_coop_leash_plan.cpp
)
target_include_directories(gow2_coop_leash_test PRIVATE src)

# Host-side tests of the PC Options menu's pure parts (no game data, no SDK).
add_executable(gow2_toml_edit_test EXCLUDE_FROM_ALL tools/tests/toml_edit_test.cpp src/gow2_toml_edit.cpp)
add_executable(gow2_options_catalog_test EXCLUDE_FROM_ALL
    tools/tests/options_catalog_test.cpp src/gow2_options_catalog.cpp)
add_executable(gow2_options_model_test EXCLUDE_FROM_ALL
    tools/tests/options_model_test.cpp src/gow2_options_model.cpp src/gow2_options_catalog.cpp)
add_executable(gow2_options_input_test EXCLUDE_FROM_ALL
    tools/tests/options_input_test.cpp src/gow2_options_input.cpp)
add_executable(gow2_options_values_test EXCLUDE_FROM_ALL
    tools/tests/options_values_test.cpp src/gow2_options_values_text.cpp)
add_executable(gow2_options_actions_test EXCLUDE_FROM_ALL
    tools/tests/options_actions_test.cpp src/gow2_host_line.cpp)
add_executable(gow2_fps_cap_test EXCLUDE_FROM_ALL tools/tests/fps_cap_test.cpp)
add_executable(gow2_perf_hud_core_test EXCLUDE_FROM_ALL tools/tests/perf_hud_core_test.cpp)
add_executable(gow2_audio_volume_test EXCLUDE_FROM_ALL tools/tests/audio_volume_test.cpp)
add_executable(gow2_coalesced_text_test EXCLUDE_FROM_ALL tools/tests/coalesced_text_test.cpp)
add_executable(gow2_prompt_scan_test EXCLUDE_FROM_ALL tools/tests/prompt_scan_test.cpp src/gow2_prompt_scan.cpp)
add_executable(gow2_keycaps_test EXCLUDE_FROM_ALL tools/tests/keycaps_test.cpp src/gow2_keycaps.cpp)
add_executable(gow2_atlas_image_test EXCLUDE_FROM_ALL tools/tests/atlas_image_test.cpp src/gow2_atlas_image.cpp)
add_executable(gow2_keycap_compose_test EXCLUDE_FROM_ALL tools/tests/keycap_compose_test.cpp src/gow2_keycap_compose.cpp src/gow2_atlas_image.cpp)
add_executable(gow2_skip_key_test EXCLUDE_FROM_ALL tools/tests/skip_key_test.cpp)
add_executable(gow2_widescreen_math_test EXCLUDE_FROM_ALL tools/tests/widescreen_math_test.cpp)
add_executable(gow2_mouse_feel_test EXCLUDE_FROM_ALL tools/tests/mouse_feel_test.cpp)
add_executable(gow2_native_bindings_test EXCLUDE_FROM_ALL tools/tests/native_bindings_test.cpp
    src/gow2_key_names.cpp src/gow2_native_bindings.cpp)
foreach(_options_test gow2_toml_edit_test gow2_options_catalog_test gow2_options_model_test
        gow2_options_input_test gow2_options_values_test gow2_options_actions_test gow2_fps_cap_test
        gow2_audio_volume_test gow2_coalesced_text_test gow2_prompt_scan_test gow2_keycaps_test gow2_native_bindings_test gow2_mouse_feel_test gow2_atlas_image_test gow2_keycap_compose_test gow2_skip_key_test gow2_widescreen_math_test gow2_perf_hud_core_test)
    target_include_directories(${_options_test} PRIVATE src)
endforeach()

# SDL's gamepad mapping database; the input driver looks for it in the working directory.
add_custom_command(TARGET gow2 POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${CMAKE_CURRENT_SOURCE_DIR}/config/gamecontrollerdb.txt
            $<TARGET_FILE_DIR:gow2>/gamecontrollerdb.txt
    COMMENT "Installing gamecontrollerdb.txt beside gow2.exe")

# The keycap artwork the game composes the keycap pack from (src/gow2_keycap_pack.cpp).
add_custom_command(TARGET gow2 POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:gow2>/assets/keycaps
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${CMAKE_CURRENT_SOURCE_DIR}/assets/keycaps/overlay0.png
            ${CMAKE_CURRENT_SOURCE_DIR}/assets/keycaps/overlay1.png
            $<TARGET_FILE_DIR:gow2>/assets/keycaps
    COMMENT "Installing the keycap artwork beside gow2.exe")

# Default settings, read by the runtime from gow2.toml beside the exe.
add_custom_command(TARGET gow2 POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${CMAKE_CURRENT_SOURCE_DIR}/config/gow2.toml
            $<TARGET_FILE_DIR:gow2>/gow2.toml
    COMMENT "Installing gow2.toml beside gow2.exe")

add_custom_command(TARGET gow2 POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:gow2>/scripts"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/scripts/host-online.ps1"
            "${CMAKE_CURRENT_SOURCE_DIR}/scripts/host-online-upnp.ps1"
            "${CMAKE_CURRENT_SOURCE_DIR}/scripts/host-online-state.ps1"
            "$<TARGET_FILE_DIR:gow2>/scripts"
    COMMENT "Installing hosting scripts beside gow2.exe"
    VERBATIM)

# The SDK DLLs built from source (scripts/build-sdk.ps1 builds them into out/sdk). When they are
# there, they replace the stock rexruntime.dll / rexgpu-xenos.dll that the SDK stages next to the exe.
set(GOW2_SDK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/out/sdk" CACHE PATH "Folder with the self-built rexruntime.dll and rexgpu-xenos.dll")
file(GLOB GOW2_FIDELITYFX_DLLS "${GOW2_SDK_DIR}/amd_fidelityfx_*.dll" "${GOW2_SDK_DIR}/nvngx_dlss.dll")
# A separate target that runs on every build: a POST_BUILD step only runs when gow2.exe relinks,
# so a rebuilt SDK would otherwise never reach the exe folder. It runs after gow2 so the stock
# DLLs that rexglue_setup_target stages there do not overwrite these.
if(EXISTS "${GOW2_SDK_DIR}/rexgpu-xenos.dll" AND EXISTS "${GOW2_SDK_DIR}/rexruntime.dll")
    add_custom_target(gow2_sdk_dlls ALL
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${GOW2_SDK_DIR}/rexgpu-xenos.dll" "${GOW2_SDK_DIR}/rexruntime.dll" ${GOW2_FIDELITYFX_DLLS}
                $<TARGET_FILE_DIR:gow2>
        COMMENT "Using the self-built SDK DLLs from ${GOW2_SDK_DIR}"
        VERBATIM)
    message(STATUS "Self-built SDK DLLs: ${GOW2_SDK_DIR}")
else()
    add_custom_target(gow2_sdk_dlls)
    message(STATUS "Self-built SDK DLLs: not built (run scripts/build-sdk.ps1); the stock SDK DLLs are used")
endif()
add_dependencies(gow2_sdk_dlls gow2)

# Post-codegen patchers. Each rewrites the generated sources before they are compiled, chained
# by stamps because they edit the same files.
#   switchtrap  jump tables codegen under-counted and unresolved branches: dispatch at runtime
#   gamepatch   xenia-canary community patches for this XEX, each behind a gow2_* cvar
find_package(Python3 COMPONENTS Interpreter REQUIRED)
set(GOW2_GEN_DIR ${CMAKE_CURRENT_SOURCE_DIR}/generated/default)
set(_prev_stamp ${GOW2_GEN_DIR}/codegen.build.stamp)
macro(gow2_patch name script description)
    set(_stamp ${GOW2_GEN_DIR}/${name}.build.stamp)
    add_custom_command(OUTPUT ${_stamp}
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/${script}
                ${GOW2_GEN_DIR}/*.cpp
        COMMAND ${CMAKE_COMMAND} -E touch ${_stamp}
        DEPENDS ${_prev_stamp}
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        COMMENT "${description}"
        VERBATIM)
    add_custom_target(gow2_${name}_patch DEPENDS ${_stamp})
    add_dependencies(gow2_recomp gow2_${name}_patch)
    add_dependencies(gow2 gow2_${name}_patch)
    set(_prev_stamp ${_stamp})
endmacro()

gow2_patch(switchtrap patch_switch_traps.py "Patching switch traps in generated code")
gow2_patch(gamepatch patch_game_patches.py "Applying the game patches")

# A patcher that rewrites an already-compiled file after ninja planned its work would link a
# stale object and still report success. Fail the build in that case; build again.
add_custom_command(TARGET gow2 POST_BUILD
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/check_objects_fresh.py
            ${GOW2_GEN_DIR}
            ${CMAKE_BINARY_DIR}/CMakeFiles/gow2_recomp.dir/generated/default
    COMMENT "Checking that no patched source is newer than its object"
    VERBATIM)

# The upstream-trial executable (scripts/build-launchers.ps1 puts it in upstream/ for the
# GoW2_*_Upstream launchers): the same sources and the same recompiled objects as gow2, built with
# GOW2_UPSTREAM_TRIAL so the game-side changes taken from upstream for comparison are compiled in
# (the limiter pacing and the Tab/console fix behind that define, and the idle engine worker).
# Not part of the default build: cmake --build <dir> --target gow2_upstream.
get_target_property(_gow2_sources gow2 SOURCES)
add_executable(gow2_upstream WIN32 EXCLUDE_FROM_ALL ${_gow2_sources} src/gow2_idle_worker.cpp)
foreach(_property LINK_LIBRARIES INCLUDE_DIRECTORIES COMPILE_OPTIONS COMPILE_DEFINITIONS LINK_OPTIONS)
    get_target_property(_value gow2 ${_property})
    if(_value)
        set_property(TARGET gow2_upstream PROPERTY ${_property} ${_value})
    endif()
endforeach()
target_compile_definitions(gow2_upstream PRIVATE GOW2_UPSTREAM_TRIAL=1)
# A linker map names the "exe+0x..." host functions that gow2_stall_sampler_ms reports.
target_link_options(gow2_upstream PRIVATE "LINKER:/MAP:$<TARGET_FILE_DIR:gow2_upstream>/gow2_upstream.map")
add_dependencies(gow2_upstream gow2_codegen)
