cmake_minimum_required(VERSION 3.16)
project(foil_host C CXX ASM)
set(CMAKE_C_STANDARD 11)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
get_filename_component(ROOT ${CMAKE_CURRENT_LIST_DIR}/../.. ABSOLUTE)
set(WAMR_ROOT_DIR "" CACHE PATH "wasm-micro-runtime checkout (tools/fetch.sh)")
set(LVGL_DIR "" CACHE PATH "LVGL 9.5.0 checkout (tools/fetch.sh)")
set(LIBWEBP_DIR "${ROOT}/.deps/libwebp" CACHE PATH "libwebp checkout (tools/fetch.sh)")

set(WAMR_BUILD_PLATFORM linux)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64)$")
  set(WAMR_BUILD_TARGET AARCH64)
else()
  set(WAMR_BUILD_TARGET X86_64)
endif()
set(WAMR_BUILD_INTERP 1)
set(WAMR_BUILD_FAST_INTERP 1)
set(WAMR_BUILD_AOT 0)
set(WAMR_BUILD_JIT 0)
set(WAMR_BUILD_LIBC_BUILTIN 0)
set(WAMR_BUILD_LIBC_WASI 0)
set(WAMR_BUILD_SIMD 0)
set(WAMR_BUILD_REF_TYPES 1)
set(WAMR_BUILD_BULK_MEMORY 1)
# Shrinking would hand a cartridge less than the 64 KB its fixed addresses rely on.
set(WAMR_BUILD_SHRUNK_MEMORY 0)
# A program that never comes back is ended after so many instructions.
set(WAMR_BUILD_INSTRUCTION_METERING 1)
option(FOIL_ASAN "memory checks" OFF)
if(FOIL_ASAN)
  add_compile_options(-fsanitize=address -fno-omit-frame-pointer -g)
  add_link_options(-fsanitize=address)
  set(WAMR_DISABLE_HW_BOUND_CHECK 1)
endif()
include(${WAMR_ROOT_DIR}/build-scripts/runtime_lib.cmake)
add_library(wamr STATIC ${WAMR_RUNTIME_LIB_SOURCE})
target_link_libraries(wamr PUBLIC m pthread dl)

file(GLOB GB ${ROOT}/third_party/gnuboy/*.c)
file(GLOB W4 ${ROOT}/third_party/wasm4/*.c)
file(GLOB NES ${ROOT}/third_party/nofrendo/*.c ${ROOT}/third_party/nofrendo/nes/*.c ${ROOT}/third_party/nofrendo/mappers/*.c)
# Only these files see nofrendo's folder: its config.h shares a name with the runtime's.
set_source_files_properties(${ROOT}/core/engine_nes.c ${NES} PROPERTIES INCLUDE_DIRECTORIES ${ROOT}/third_party/nofrendo)
include(${ROOT}/ports/rust.cmake)
foil_rust(rust TABLET CORES demo)
# The tests that have no screens leave out the tablet's, and with them the calls into LVGL.
add_link_options(-Wl,--gc-sections)

include(${ROOT}/ports/cores.cmake)
foil_cores(CORES)
add_library(engines STATIC ${ROOT}/core/engine.c ${ROOT}/core/core_engine.c ${ROOT}/core/core_file.c ${ROOT}/core/keep.c ${ROOT}/core/engine_gb.c ${ROOT}/core/engine_w4.c
  ${ROOT}/core/engine_nes.c ${ROOT}/core/engine_app.c ${ROOT}/core/hub_json.c ${ROOT}/core/widget_conf.c ${ROOT}/core/sha256.c ${ROOT}/core/wasm_host.c ${ROOT}/core/canvas.c ${ROOT}/core/sounds.c ${ROOT}/core/squeeze.c ${ROOT}/core/rom.c ${GB} ${W4} ${NES} ${CORES})
target_include_directories(engines PUBLIC ${ROOT}/core
  PRIVATE ${ROOT}/core/shim ${ROOT}/third_party/gnuboy ${ROOT}/third_party/wasm4)
target_compile_definitions(engines PRIVATE RETRO_GO=1 SAMPLE_RATE=32000 FOIL_CORES=1)
set_source_files_properties(${ROOT}/core/core_engine.c PROPERTIES COMPILE_DEFINITIONS "FOIL_PLUGGED=${rust_plugged}")
target_compile_options(engines PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions$<SEMICOLON>-fno-rtti>)
find_package(ZLIB REQUIRED)
target_link_libraries(engines PUBLIC wamr ZLIB::ZLIB foil_rust)

add_executable(core_test ${ROOT}/tests/core_test.c)
target_link_libraries(core_test engines)
target_compile_options(core_test PRIVATE -Wall -Wextra)
add_executable(engine_test ${ROOT}/tests/engine_test.c)
target_link_libraries(engine_test engines)

add_executable(window_test ${ROOT}/tests/window_test.c ${GB})
target_include_directories(window_test PRIVATE ${ROOT}/core ${ROOT}/core/shim ${ROOT}/third_party/gnuboy)
target_compile_options(window_test PRIVATE -fsanitize=address -g)
target_link_options(window_test PRIVATE -fsanitize=address)
target_link_libraries(window_test m)

file(GLOB_RECURSE LVGL_SRC ${LVGL_DIR}/src/*.c)
add_library(lvgl STATIC ${LVGL_SRC})
target_include_directories(lvgl PUBLIC ${LVGL_DIR} ${CMAKE_CURRENT_LIST_DIR})
target_compile_definitions(lvgl PUBLIC LV_CONF_INCLUDE_SIMPLE)

# Posters: the WebP decoder and the code that keeps what it decodes. It names LVGL's
# picture type and calls nothing of LVGL, so the tests take it without the library.
include(${ROOT}/ports/libwebp.cmake)
add_library(art STATIC ${ROOT}/core/art.c ${ROOT}/core/cat_picture.c ${ROOT}/core/banner.c ${ROOT}/core/card.c ${ROOT}/core/shrink.c ${LIBWEBP_SRC})
target_include_directories(art PUBLIC ${ROOT}/core ${LVGL_DIR} ${CMAKE_CURRENT_LIST_DIR})
target_compile_definitions(art PUBLIC LV_CONF_INCLUDE_SIMPLE)
target_compile_options(art PRIVATE -Wall -Wextra)
target_link_libraries(art PUBLIC engines pthread m)

# The hub is a function inside the test, so only the poster code is linked.
add_executable(art_test ${ROOT}/tests/art_test.c ${ROOT}/core/hub_art.c)
target_compile_options(art_test PRIVATE -Wall -Wextra)
target_link_libraries(art_test art)

add_executable(clean_test ${ROOT}/tests/clean_test.c ${ROOT}/core/clean.c)
target_compile_options(clean_test PRIVATE -Wall -Wextra)
target_link_libraries(clean_test art)

add_executable(rom_test ${ROOT}/tests/rom_test.c)
target_compile_options(rom_test PRIVATE -Wall -Wextra)
target_link_libraries(rom_test engines art foil_rust)

# The terminal is plain C with nothing under it.
add_executable(tools_test ${ROOT}/tests/tools_test.c ${ROOT}/core/chats.c ${ROOT}/core/hangul.c ${ROOT}/core/recorder.c ${ROOT}/core/chime.c ${ROOT}/core/zones.c)
target_include_directories(tools_test PRIVATE ${ROOT}/core)
target_link_libraries(tools_test engines pthread m)
add_executable(term_test ${ROOT}/tests/term_test.c ${ROOT}/core/term.c)
target_include_directories(term_test PRIVATE ${ROOT}/core)
target_compile_options(term_test PRIVATE -Wall -Wextra)

# The shell: its session, the recorded link and, where the system has libssh2, real SSH.
find_package(PkgConfig)
if(PkgConfig_FOUND)
  pkg_check_modules(LIBSSH2 IMPORTED_TARGET libssh2)
endif()
add_library(shell STATIC ${ROOT}/core/shell.c ${ROOT}/core/term.c ${ROOT}/ports/shell_canned.c shell.c)
target_include_directories(shell PUBLIC ${ROOT}/core)
target_compile_options(shell PRIVATE -Wall -Wextra)
target_link_libraries(shell PUBLIC pthread)
if(LIBSSH2_FOUND)
  target_sources(shell PRIVATE ${ROOT}/ports/shell_libssh2.c)
  target_link_libraries(shell PUBLIC PkgConfig::LIBSSH2)
else()
  target_compile_definitions(shell PRIVATE FOIL_NO_SSH)
endif()
add_executable(shell_test ${ROOT}/tests/shell_test.c)
target_compile_definitions(shell_test PRIVATE FOIL_TESTS="${ROOT}/tests")
target_compile_options(shell_test PRIVATE -Wall -Wextra)
target_link_libraries(shell_test shell)

file(GLOB ASSETS ${ROOT}/ui/assets/*.c)
file(GLOB UI ${ROOT}/core/ui*.c)
list(APPEND UI ${ROOT}/core/chats.c ${ROOT}/core/hangul.c ${ROOT}/core/recorder.c ${ROOT}/core/chime.c ${ROOT}/core/zones.c)
# FOIL_EXTRA adds sources from outside the tree, such as a stand-in for the network.
set(NET ${ROOT}/core/hub.c ${ROOT}/core/widget_net.c ${ROOT}/core/hub_store.c ${ROOT}/core/hub_art.c ${ROOT}/core/hub_chat.c ${ROOT}/core/hub_voice.c ${ROOT}/core/hub_speak.c ${ROOT}/core/hub_about.c ${ROOT}/core/hub_weather.c ${ROOT}/core/hub_blue.c ${ROOT}/core/weather.c ${ROOT}/core/net_console.c net.c)
find_package(CURL REQUIRED)
add_executable(hub_test ${ROOT}/tests/hub_test.c ${ROOT}/core/recorder.c ${ROOT}/core/chime.c ${ROOT}/core/hangul.c ${ROOT}/core/library.c ${NET})
target_compile_definitions(hub_test PRIVATE UPDATE_PAUSE_MS=200 FOIL_NET_IDLE_MS=400 FOIL_PAIR_POLL_MS=100 FOIL_TESTS="${ROOT}/tests")
target_compile_options(hub_test PRIVATE -Wall -Wextra)
target_link_libraries(hub_test engines art CURL::libcurl pthread)
# The test plays the radio of a real board, which the PC port does not have.
foreach(wrapped port_wifi_fixed_name port_wifi_state port_wifi_join port_wifi_leave port_wifi_listen port_setup_submitted)
  target_link_options(hub_test PRIVATE -Wl,--wrap=${wrapped})
endforeach()

# Widgets and the network: a server inside the test, and a widget that asks it.
add_executable(widget_test ${ROOT}/tests/widget_test.c ${ROOT}/core/recorder.c ${ROOT}/core/hangul.c ${ROOT}/core/chime.c ${ROOT}/core/library.c ${NET})
target_compile_definitions(widget_test PRIVATE FOIL_TESTS="${ROOT}/tests")
target_compile_options(widget_test PRIVATE -Wall -Wextra)
target_link_libraries(widget_test engines art CURL::libcurl pthread m)

# The music on the device, with a speaker that counts.
add_executable(music_test ${ROOT}/tests/music_test.c ${ROOT}/core/chime.c ${ROOT}/core/music.c ${ROOT}/core/music_play.c ${ROOT}/core/music_files.c net.c)
target_compile_definitions(music_test PRIVATE FOIL_TABLET=1 FOIL_TESTS="${ROOT}/tests")
target_compile_options(music_test PRIVATE -Wall -Wextra)
target_link_libraries(music_test foil_rust engines art lvgl CURL::libcurl pthread m)

# The feeds against tests/fake_feed.py.
add_executable(feed_test ${ROOT}/tests/feed_test.c ${ROOT}/core/hub_feed.c net.c)
target_compile_definitions(feed_test PRIVATE FOIL_TABLET=1 FOIL_TESTS="${ROOT}/tests")
target_compile_options(feed_test PRIVATE -Wall -Wextra)
target_link_libraries(feed_test foil_rust engines art lvgl CURL::libcurl pthread m)

# A stand-in replaces the network, not the console that drives it.
if(FOIL_EXTRA)
  set(NET ${ROOT}/core/net_console.c ${ROOT}/core/weather.c ${ROOT}/tests/fake_rows.c net.c)
else()
  list(APPEND NET ${ROOT}/core/hub_rows.c)
endif()
include(${ROOT}/ports/pack.cmake)
foil_pack(PACKED)
add_executable(foil_host main.c ${UI} ${ROOT}/core/play.c ${ROOT}/core/glass.c ${ROOT}/core/widget.c ${ROOT}/core/library.c ${ROOT}/core/clean.c ${ROOT}/core/ink.c ${ROOT}/core/assets.c ${ROOT}/core/world.c ${ROOT}/tests/letters_test.c ${ROOT}/core/music.c ${ROOT}/core/music_play.c ${ROOT}/core/music_files.c ${ROOT}/core/hub_feed.c ${NET} ${ASSETS} ${FOIL_EXTRA})
target_compile_definitions(foil_host PRIVATE FOIL_ASSETS="${PACKED}" FOIL_TABLET=1 FOIL_CORES=1)
target_compile_options(foil_host PRIVATE -Wall -Wextra)
target_link_libraries(foil_host foil_rust engines art lvgl shell CURL::libcurl pthread m)
