# FunBox emulator: run FunBox effects (software/<Effect>) unchanged on a computer.
#
#   Mac:      cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build
#   Windows:  cmake -B build -A x64 -T ClangCL   (Visual Studio 2022 or newer)
#             cmake --build build --config Release
#
# Output: build/effects/<Effect>.fbfx (one library per effect), fbrender (CLI).
cmake_minimum_required(VERSION 3.25)
project(FunBoxEmulator VERSION 0.1.0 LANGUAGES C CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(FB_EMU_DIR ${CMAKE_CURRENT_SOURCE_DIR})
get_filename_component(FB_REPO_DIR ${CMAKE_CURRENT_SOURCE_DIR}/.. ABSOLUTE)
set(FB_SOFTWARE_DIR ${FB_REPO_DIR}/software)
set(FB_EFFECTS_OUT ${CMAKE_BINARY_DIR}/effects)

# clang-cl / MSVC style flags vs GCC style flags
if(MSVC)
    set(FB_NO_WARNINGS /w)
else()
    set(FB_NO_WARNINGS -w)
endif()

if(WIN32)
    # M_PI etc. (used by effects), no "unsafe function" warnings, no min/max macros
    add_compile_definitions(_USE_MATH_DEFINES _CRT_SECURE_NO_WARNINGS NOMINMAX)
endif()

if(MSVC AND NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    message(WARNING "The effects use GCC syntax (asm volatile, __attribute__). "
                    "Use clang-cl: cmake -A x64 -T ClangCL")
endif()

# ------------------------------------------------------------------ DaisySP

add_subdirectory(${FB_REPO_DIR}/DaisySP ${CMAKE_BINARY_DIR}/daisysp EXCLUDE_FROM_ALL)
add_subdirectory(${FB_REPO_DIR}/DaisySP/DaisySP-LGPL ${CMAKE_BINARY_DIR}/daisysp-lgpl EXCLUDE_FROM_ALL)
target_compile_options(DaisySP PRIVATE ${FB_NO_WARNINGS})
target_compile_options(DaisySP_LGPL PRIVATE ${FB_NO_WARNINGS})
# DaisySP-LGPL/CMakeLists.txt expects DaisySP at ../../ (another layout): add the real path
target_include_directories(DaisySP_LGPL PRIVATE
    ${FB_REPO_DIR}/DaisySP/Source ${FB_REPO_DIR}/DaisySP/Source/Utility)
target_link_libraries(DaisySP_LGPL PUBLIC DaisySP)
# DaisySP-LGPL (allpass.h) uses size_t without <cstddef>; newer toolchains do not
# provide it through other headers
if(CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    target_compile_options(DaisySP_LGPL PRIVATE /FIstddef.h)
else()
    target_compile_options(DaisySP_LGPL PRIVATE -include stddef.h)
endif()

# ------------------------------------------------------------------ stub libDaisy

# Stub headers first: they replace the hardware headers of libDaisy. Then the real
# libDaisy sources for the portable parts (controls, parameters, switches, MIDI parser).
set(FB_LIBDAISY_SRC ${FB_REPO_DIR}/libDaisy/src)

add_library(fb_stub STATIC
    ${FB_EMU_DIR}/stub/stub.cpp
    ${FB_LIBDAISY_SRC}/hid/ctrl.cpp
    ${FB_LIBDAISY_SRC}/hid/parameter.cpp
    ${FB_LIBDAISY_SRC}/hid/switch.cpp
    ${FB_LIBDAISY_SRC}/hid/midi_parser.cpp
)
target_include_directories(fb_stub PUBLIC
    ${FB_EMU_DIR}/stub
    ${FB_LIBDAISY_SRC}
    ${FB_EMU_DIR}/api
    ${FB_EMU_DIR}/runtime
    ${FB_REPO_DIR}/include
)
# UNIT_TEST=1: libDaisy's host code paths (PersistentStorage without cache flush)
target_compile_definitions(fb_stub PUBLIC UNIT_TEST=1)
target_compile_options(fb_stub PRIVATE ${FB_NO_WARNINGS})
find_package(Threads REQUIRED)
target_link_libraries(fb_stub PUBLIC Threads::Threads)

# ------------------------------------------------------------------ effects

# clang-cl: the q library (q/detail/fast_math.hpp) defines operators on __m128 when
# _MSC_VER is set. For MSVC, __m128 is a struct; for clang-cl it is a built-in vector
# type, and these operators are invalid. Effects that use q get a patched copy of the
# header (in an include folder before q's own), which uses the clang/GCC code path.
set(FB_QFIX_DIR "")
set(fb_fast_math ${FB_REPO_DIR}/q/q_lib/include/q/detail/fast_math.hpp)
if(MSVC AND CMAKE_CXX_COMPILER_ID STREQUAL "Clang" AND EXISTS ${fb_fast_math})
    file(READ ${fb_fast_math} fb_fm)
    string(REPLACE "#if _MSC_VER && !__INTEL_COMPILER"
                   "#if _MSC_VER && !__INTEL_COMPILER && !__clang__" fb_fm "${fb_fm}")
    set(FB_QFIX_DIR ${CMAKE_BINARY_DIR}/qfix)
    file(WRITE ${FB_QFIX_DIR}/q/detail/fast_math.hpp "${fb_fm}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${fb_fast_math})
endif()

# fb_add_effect(<Name> MAIN <dir/main.cpp> [SOURCES ...] [INCLUDES ...] [DEFINES ...]
#               [CXX_STD 17|20] [LGPL])
# Paths of MAIN and SOURCES are relative to software/, INCLUDES relative to the repo.
add_custom_target(fb_effects)

function(fb_add_effect NAME)
    cmake_parse_arguments(FX "LGPL" "MAIN;CXX_STD" "SOURCES;INCLUDES;DEFINES" ${ARGN})
    set(main_in ${FB_SOFTWARE_DIR}/${FX_MAIN})
    if(NOT EXISTS ${main_in})
        message(STATUS "FunBox emulator: skip ${NAME} (${FX_MAIN} not found)")
        return()
    endif()
    get_filename_component(main_dir ${main_in} DIRECTORY)
    get_filename_component(main_file ${main_in} NAME)
    set(main_out ${CMAKE_BINARY_DIR}/fx/${NAME}/${main_file})

    add_custom_command(
        OUTPUT ${main_out}
        COMMAND ${CMAKE_COMMAND} -DIN=${main_in} -DOUT=${main_out}
                -P ${FB_EMU_DIR}/tools/rewrite_main.cmake
        DEPENDS ${main_in} ${FB_EMU_DIR}/tools/rewrite_main.cmake
        COMMENT "FunBox emulator: prepare ${FX_MAIN}"
        VERBATIM)

    set(sources ${main_out} ${FB_EMU_DIR}/runtime/runtime.cpp)
    foreach(src ${FX_SOURCES})
        list(APPEND sources ${FB_SOFTWARE_DIR}/${src})
    endforeach()

    set(target fx_${NAME})
    add_library(${target} MODULE ${sources})
    target_link_libraries(${target} PRIVATE fb_stub DaisySP)
    if(FX_LGPL)
        target_link_libraries(${target} PRIVATE DaisySP_LGPL)
        target_compile_definitions(${target} PRIVATE USE_DAISYSP_LGPL)
    endif()

    set(includes ${main_dir})
    foreach(inc ${FX_INCLUDES})
        list(APPEND includes ${FB_REPO_DIR}/${inc})
    endforeach()
    target_include_directories(${target} PRIVATE ${includes})
    if(FB_QFIX_DIR AND "q/q_lib/include" IN_LIST FX_INCLUDES)
        target_include_directories(${target} BEFORE PRIVATE ${FB_QFIX_DIR})
    endif()
    target_compile_definitions(${target} PRIVATE FB_EFFECT_NAME="${NAME}" ${FX_DEFINES})
    target_compile_options(${target} PRIVATE ${FB_NO_WARNINGS})

    if(NOT FX_CXX_STD)
        set(FX_CXX_STD 17)
    endif()
    set_target_properties(${target} PROPERTIES
        OUTPUT_NAME ${NAME}
        PREFIX ""
        SUFFIX ".fbfx"
        CXX_STANDARD ${FX_CXX_STD}
        CXX_EXTENSIONS ON
        CXX_VISIBILITY_PRESET hidden
        LIBRARY_OUTPUT_DIRECTORY ${FB_EFFECTS_OUT}
        LIBRARY_OUTPUT_DIRECTORY_RELEASE ${FB_EFFECTS_OUT}
        LIBRARY_OUTPUT_DIRECTORY_DEBUG ${FB_EFFECTS_OUT}
        LIBRARY_OUTPUT_DIRECTORY_RELWITHDEBINFO ${FB_EFFECTS_OUT}
        RUNTIME_OUTPUT_DIRECTORY ${FB_EFFECTS_OUT}
        RUNTIME_OUTPUT_DIRECTORY_RELEASE ${FB_EFFECTS_OUT}
        RUNTIME_OUTPUT_DIRECTORY_DEBUG ${FB_EFFECTS_OUT}
        RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO ${FB_EFFECTS_OUT})
    add_dependencies(fb_effects ${target})

    # For the shell: the source folder of the effect (hot reload watches it)
    set_property(GLOBAL APPEND PROPERTY FB_EFFECT_LIST "${NAME}|${main_dir}")
endfunction()

include(${FB_EMU_DIR}/effects.cmake)

# List of effects + source folders for the shell (hot reload)
get_property(fb_effect_list GLOBAL PROPERTY FB_EFFECT_LIST)
string(REPLACE ";" "\n" fb_effect_lines "${fb_effect_list}")
file(WRITE ${FB_EFFECTS_OUT}/effects.txt "${fb_effect_lines}\n")

# ------------------------------------------------------------------ plugin + standalone (JUCE)

option(FB_BUILD_PLUGIN "Build the JUCE plugin (VST3/AU) and the standalone app" ON)
if(FB_BUILD_PLUGIN)
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.15
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)

    set(fb_formats VST3 Standalone)
    if(APPLE)
        list(APPEND fb_formats AU)
    endif()

    juce_add_plugin(FunBoxEmulator
        COMPANY_NAME "FunBox"
        PRODUCT_NAME "FunBox Emulator"
        BUNDLE_ID "com.funbox.emulator"
        FORMATS ${fb_formats}
        PLUGIN_MANUFACTURER_CODE Fnbx
        PLUGIN_CODE Fbem
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT TRUE
        NEEDS_MIDI_OUTPUT FALSE
        IS_MIDI_EFFECT FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS FALSE
        COPY_PLUGIN_AFTER_BUILD FALSE
        MICROPHONE_PERMISSION_ENABLED TRUE
        MICROPHONE_PERMISSION_TEXT "The FunBox emulator processes the audio input.")

    juce_generate_juce_header(FunBoxEmulator)
    target_sources(FunBoxEmulator PRIVATE
        ${FB_EMU_DIR}/shell/PluginProcessor.cpp
        ${FB_EMU_DIR}/shell/PluginEditor.cpp
        ${FB_EMU_DIR}/shell/EffectInstance.cpp)
    target_include_directories(FunBoxEmulator PRIVATE ${FB_EMU_DIR}/api ${FB_EMU_DIR}/shell)
    target_compile_definitions(FunBoxEmulator PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        FB_DEFAULT_BUILD_DIR="${CMAKE_BINARY_DIR}"
        FB_CMAKE_COMMAND="${CMAKE_COMMAND}")
    target_link_libraries(FunBoxEmulator
        PRIVATE juce::juce_audio_utils
        PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
    # The effects must exist when the plugin starts
    add_dependencies(FunBoxEmulator fb_effects)

    # Test of the shell without an audio device (processor, effects, editor snapshot)
    juce_add_console_app(fbshelltest PRODUCT_NAME "fbshelltest")
    juce_generate_juce_header(fbshelltest)
    target_sources(fbshelltest PRIVATE
        ${FB_EMU_DIR}/test/shell_test.cpp
        ${FB_EMU_DIR}/shell/PluginProcessor.cpp
        ${FB_EMU_DIR}/shell/PluginEditor.cpp
        ${FB_EMU_DIR}/shell/EffectInstance.cpp)
    target_include_directories(fbshelltest PRIVATE ${FB_EMU_DIR}/api ${FB_EMU_DIR}/shell)
    target_compile_definitions(fbshelltest PRIVATE
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1
        FB_DEFAULT_BUILD_DIR="${CMAKE_BINARY_DIR}" FB_CMAKE_COMMAND="${CMAKE_COMMAND}")
    target_link_libraries(fbshelltest PRIVATE juce::juce_audio_utils
        PUBLIC juce::juce_recommended_config_flags)
    set_target_properties(fbshelltest PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
        RUNTIME_OUTPUT_DIRECTORY_RELEASE ${CMAKE_BINARY_DIR}
        RUNTIME_OUTPUT_DIRECTORY_DEBUG ${CMAKE_BINARY_DIR})
endif()

# ------------------------------------------------------------------ tools

add_executable(fbrender ${FB_EMU_DIR}/render/fbrender.cpp)
target_include_directories(fbrender PRIVATE ${FB_EMU_DIR}/api)
target_link_libraries(fbrender PRIVATE ${CMAKE_DL_LIBS})
set_target_properties(fbrender PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
    RUNTIME_OUTPUT_DIRECTORY_RELEASE ${CMAKE_BINARY_DIR}
    RUNTIME_OUTPUT_DIRECTORY_DEBUG ${CMAKE_BINARY_DIR})
