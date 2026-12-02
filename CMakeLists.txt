cmake_minimum_required(VERSION 3.24)
project(m5unified_sdl_harness LANGUAGES C CXX)

if(POLICY CMP0169)
    cmake_policy(SET CMP0169 OLD)
endif()

include(FetchContent)
find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)
find_package(Threads REQUIRED)

set(M5_SDL_BOARD "board_M5StackCoreS3SE" CACHE STRING "M5GFX board hint (e.g., board_M5StackCoreS3SE, board_M5StackCoreS3)")
set(M5_SDL_SCALE "2" CACHE STRING "Initial SDL window scale factor")
option(M5_SDL_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)

FetchContent_Declare(
    m5gfx
    GIT_REPOSITORY https://github.com/m5stack/M5GFX.git
    GIT_TAG        0.3.0
    GIT_SHALLOW    TRUE
)
FetchContent_Declare(
    m5unified
    GIT_REPOSITORY https://github.com/m5stack/M5Unified.git
    GIT_TAG        0.2.29
    GIT_SHALLOW    TRUE
)

# M5GFX and M5Unified root CMakeLists.txt files target ESP-IDF (register_component).
# Populate sources only and define native SDL2 static libraries explicitly.
FetchContent_GetProperties(m5gfx)
if(NOT m5gfx_POPULATED)
    FetchContent_Populate(m5gfx)
endif()

FetchContent_GetProperties(m5unified)
if(NOT m5unified_POPULATED)
    FetchContent_Populate(m5unified)
endif()

add_library(m5gfx_sdl STATIC
    "${m5gfx_SOURCE_DIR}/src/M5GFX.cpp"
    "${m5gfx_SOURCE_DIR}/src/lgfx/Fonts/IPA/lgfx_font_japan.c"
    "${m5gfx_SOURCE_DIR}/src/lgfx/Fonts/efont/lgfx_efont_cn.c"
    "${m5gfx_SOURCE_DIR}/src/lgfx/Fonts/efont/lgfx_efont_ja.c"
    "${m5gfx_SOURCE_DIR}/src/lgfx/Fonts/efont/lgfx_efont_kr.c"
    "${m5gfx_SOURCE_DIR}/src/lgfx/Fonts/efont/lgfx_efont_tw.c"
    "${m5gfx_SOURCE_DIR}/src/lgfx/utility/lgfx_miniz.c"
    "${m5gfx_SOURCE_DIR}/src/lgfx/utility/lgfx_pngle.c"
    "${m5gfx_SOURCE_DIR}/src/lgfx/utility/lgfx_qoi.c"
    "${m5gfx_SOURCE_DIR}/src/lgfx/utility/lgfx_qrcode.c"
    "${m5gfx_SOURCE_DIR}/src/lgfx/utility/lgfx_tjpgd.c"
    "${m5gfx_SOURCE_DIR}/src/lgfx/v1/LGFXBase.cpp"
    "${m5gfx_SOURCE_DIR}/src/lgfx/v1/lgfx_fonts.cpp"
    "${m5gfx_SOURCE_DIR}/src/lgfx/v1/lgfx_v1.cpp"
    "${m5gfx_SOURCE_DIR}/src/lgfx/v1/lgfx_v1_panel.cpp"
    "${m5gfx_SOURCE_DIR}/src/lgfx/v1/lgfx_v1_platforms.cpp"
    "${m5gfx_SOURCE_DIR}/src/lgfx/v1/lgfx_v1_touch.cpp"
    "${m5gfx_SOURCE_DIR}/src/lgfx/v1/panel/Panel_M5HDMI.cpp"
)
target_include_directories(m5gfx_sdl PUBLIC "${m5gfx_SOURCE_DIR}/src")
target_compile_features(m5gfx_sdl PUBLIC cxx_std_14)
target_compile_definitions(m5gfx_sdl PUBLIC
    M5GFX_BOARD=${M5_SDL_BOARD}
    M5GFX_SCALE=${M5_SDL_SCALE}
)
target_link_libraries(m5gfx_sdl PUBLIC PkgConfig::SDL2 Threads::Threads)

add_library(m5unified_sdl STATIC
    "${m5unified_SOURCE_DIR}/src/M5Unified.cpp"
)
target_include_directories(m5unified_sdl PUBLIC "${m5unified_SOURCE_DIR}/src")
target_compile_features(m5unified_sdl PUBLIC cxx_std_14)
target_link_libraries(m5unified_sdl PUBLIC m5gfx_sdl)

add_library(m5_sdl_harness STATIC
    harness/src/sdl_main.cpp
)
target_include_directories(m5_sdl_harness PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/harness/include"
)
target_compile_features(m5_sdl_harness PUBLIC cxx_std_14)
target_link_libraries(m5_sdl_harness PUBLIC m5unified_sdl)

if(M5_SDL_SANITIZERS)
    foreach(_tgt m5gfx_sdl m5unified_sdl m5_sdl_harness)
        target_compile_options(${_tgt} PUBLIC -fsanitize=address,undefined -fno-omit-frame-pointer -g)
        target_link_options(${_tgt} PUBLIC -fsanitize=address,undefined)
    endforeach()
endif()

add_executable(m5_minimal_example
    examples/minimal/main.cpp
)
target_link_libraries(m5_minimal_example PRIVATE m5_sdl_harness)

add_executable(m5_thread_spike
    examples/thread_spike/main.cpp
)
target_link_libraries(m5_thread_spike PRIVATE m5_sdl_harness)
