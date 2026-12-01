cmake_minimum_required(VERSION 3.20)
project(abc_sdl C CXX)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
# Plain C17 hides POSIX names (dirent, strcasecmp, mkdir); ask for them.
add_compile_definitions(_POSIX_C_SOURCE=200809L)
# C++ only for the vendored ymfm OPL3 emulator and its C wrapper (src/opl.cpp).
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

add_compile_options(-Wall -Wextra -Wpedantic -Wshadow -Wno-unused-parameter)

# Fuzzing build (clang only): abc_core and one libFuzzer target per format
# reader, with ASan/UBSan; no player.  tools/check runs them.
option(ABC_FUZZ "Build the libFuzzer targets in tests/fuzz instead of the game" OFF)
if(ABC_FUZZ)
  add_compile_options(-fsanitize=fuzzer-no-link,address,undefined -fno-omit-frame-pointer -g)
  add_link_options(-fsanitize=address,undefined)
endif()

# abc_core: the disc format readers and the FM music synth, headless (no
# SDL).  Shared by the player and abc-tool.
set(ABC_CORE_SOURCES
  src/util.c
  src/discimage.c
  src/dfm.c
  src/ne.c
  src/bmp.c
  src/wav.c
  src/midi.c
  src/rng.c
  src/fmsynth.c
  src/opl.cpp
  third_party/ymfm/ymfm_opl.cpp
  third_party/ymfm/ymfm_adpcm.cpp
  third_party/ymfm/ymfm_pcm.cpp
)
# Third-party code is kept unmodified; do not warn about it.
set_source_files_properties(
  third_party/ymfm/ymfm_opl.cpp
  third_party/ymfm/ymfm_adpcm.cpp
  third_party/ymfm/ymfm_pcm.cpp
  PROPERTIES COMPILE_OPTIONS "-w")
add_library(abc_core STATIC ${ABC_CORE_SOURCES})
target_include_directories(abc_core PUBLIC src PRIVATE third_party/ymfm)
if(NOT WIN32)
  target_link_libraries(abc_core PUBLIC m)
endif()

if(ABC_FUZZ)
  foreach(target DFM BMP WAV MIDI NE)
    string(TOLOWER ${target} name)
    add_executable(fuzz_${name} tests/fuzz/fuzz.c)
    target_compile_definitions(fuzz_${name} PRIVATE FUZZ_${target}=1)
    target_link_libraries(fuzz_${name} PRIVATE abc_core)
    target_link_options(fuzz_${name} PRIVATE -fsanitize=fuzzer)
    set_target_properties(fuzz_${name} PROPERTIES LINKER_LANGUAGE CXX)
  endforeach()
  return()
endif()

set(ABC_SOURCES
  src/main.c
  src/clock.c
  src/fixes.c
  src/touch.c
  src/settings.c
  src/viewer.c
  src/audio.c
  src/scene.c
  src/modules.c
  src/font.c
  src/video.c
  src/recipes.c
  src/platform/platform.c
)

if(ANDROID)
  find_package(SDL3 REQUIRED CONFIG)
  find_package(SDL3_image REQUIRED CONFIG)
  find_package(SDL3_mixer REQUIRED CONFIG)

  add_library(main SHARED ${ABC_SOURCES})
  target_compile_definitions(main PRIVATE ABC_ANDROID=1 __ANDROID__=1)
  target_include_directories(main PRIVATE src)
  target_link_libraries(main PRIVATE
    abc_core
    SDL3::SDL3
    SDL3_image::SDL3_image
    SDL3_mixer::SDL3_mixer
    android
    log
    m
  )

  set(ABC_FFMPEG_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/third_party/ffmpeg/${ANDROID_ABI}")
  if(EXISTS "${ABC_FFMPEG_ROOT}/lib/libavcodec.a")
    target_compile_definitions(main PRIVATE HAVE_FFMPEG=1)
    target_include_directories(main PRIVATE "${ABC_FFMPEG_ROOT}/include")
    target_link_libraries(main PRIVATE
      "${ABC_FFMPEG_ROOT}/lib/libavformat.a"
      "${ABC_FFMPEG_ROOT}/lib/libavcodec.a"
      "${ABC_FFMPEG_ROOT}/lib/libswresample.a"
      "${ABC_FFMPEG_ROOT}/lib/libswscale.a"
      "${ABC_FFMPEG_ROOT}/lib/libavutil.a"
      z
    )
    message(STATUS "Android FFmpeg found for ${ANDROID_ABI}")
  else()
    message(STATUS "Android FFmpeg not found for ${ANDROID_ABI}; video disabled")
  endif()
else()
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(SDL3 REQUIRED IMPORTED_TARGET sdl3)
  pkg_check_modules(SDL3_IMAGE REQUIRED IMPORTED_TARGET sdl3-image)
  pkg_check_modules(SDL3_MIXER REQUIRED IMPORTED_TARGET sdl3-mixer)
  pkg_check_modules(FFMPEG IMPORTED_TARGET libavformat libavcodec libavutil libswscale libswresample)

  add_executable(abc-sdl ${ABC_SOURCES})
  target_include_directories(abc-sdl PRIVATE src)
  target_link_libraries(abc-sdl PRIVATE
    abc_core
    PkgConfig::SDL3
    PkgConfig::SDL3_IMAGE
    PkgConfig::SDL3_MIXER
    m
  )

  if(FFMPEG_FOUND)
    target_compile_definitions(abc-sdl PRIVATE HAVE_FFMPEG=1)
    target_link_libraries(abc-sdl PRIVATE PkgConfig::FFMPEG)
    message(STATUS "FFmpeg found - AVI playback enabled")
  else()
    message(STATUS "FFmpeg not found - AVI playback disabled")
  endif()
endif()

# abc-tool: headless format dumps and self-test (desktop only).
if(NOT ANDROID)
  add_executable(abc-tool src/tool/abc_tool.c)
  target_link_libraries(abc-tool PRIVATE abc_core)
  # abc_core contains C++ (the OPL3 emulator): link with the C++ driver.
  set_target_properties(abc-tool PROPERTIES LINKER_LANGUAGE CXX)
endif()
