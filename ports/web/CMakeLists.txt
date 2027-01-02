# The browser build. Configure with Emscripten's emcmake; see build.sh.
cmake_minimum_required(VERSION 3.16)
project(foil_web C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_BUILD_TYPE Release)
get_filename_component(ROOT ${CMAKE_CURRENT_LIST_DIR}/../.. ABSOLUTE)
set(WAMR_ROOT_DIR ${ROOT}/.deps/wamr)
set(LVGL_DIR ${ROOT}/.deps/lvgl)
set(FOIL_GAMES "" CACHE PATH "folder whose games/ goes onto the page")
add_compile_options(-pthread -O2)
add_link_options(-pthread)

set(WAMR_BUILD_PLATFORM linux)
set(WAMR_BUILD_TARGET X86_32)
set(WAMR_BUILD_INVOKE_NATIVE_GENERAL 1)
set(WAMR_DISABLE_HW_BOUND_CHECK 1)
set(WAMR_BUILD_INTERP 1)
set(WAMR_BUILD_FAST_INTERP 1)
set(WAMR_BUILD_AOT 0)
set(WAMR_BUILD_JIT 0)
set(WAMR_BUILD_LIBC_BUILTIN 0)
set(WAMR_BUILD_LIBC_WASI 0)
set(WAMR_BUILD_SIMD 0)
set(WAMR_BUILD_REF_TYPES 1)
set(WAMR_BUILD_BULK_MEMORY 1)
set(WAMR_BUILD_SHRUNK_MEMORY 0)
# A program that never comes back is ended after so many instructions.
set(WAMR_BUILD_INSTRUCTION_METERING 1)
include(${WAMR_ROOT_DIR}/build-scripts/runtime_lib.cmake)
add_library(wamr STATIC ${WAMR_RUNTIME_LIB_SOURCE})
# Emscripten's C library already has the WASI types the runtime would bring; one copy is kept.
target_compile_definitions(wamr PRIVATE _PLATFORM_WASI_TYPES_H)
target_compile_options(wamr PRIVATE -include wasi/api.h)

file(GLOB GB ${ROOT}/third_party/gnuboy/*.c)
file(GLOB W4 ${ROOT}/third_party/wasm4/*.c)
file(GLOB NES ${ROOT}/third_party/nofrendo/*.c ${ROOT}/third_party/nofrendo/nes/*.c ${ROOT}/third_party/nofrendo/mappers/*.c)
# Only these files see nofrendo's folder: its config.h shares a name with the runtime's.
set_source_files_properties(${ROOT}/core/engine_nes.c ${NES} PROPERTIES INCLUDE_DIRECTORIES ${ROOT}/third_party/nofrendo)
include(${ROOT}/ports/rust.cmake)
foil_rust(rust TABLET)

add_library(engines STATIC ${ROOT}/core/engine.c ${ROOT}/core/core_engine.c ${ROOT}/core/core_file.c ${ROOT}/core/keep.c ${ROOT}/core/engine_gb.c ${ROOT}/core/engine_w4.c
  ${ROOT}/core/engine_nes.c ${ROOT}/core/engine_app.c ${ROOT}/core/hub_json.c ${ROOT}/core/changes.c ${ROOT}/core/widget_conf.c ${ROOT}/core/sha256.c ${ROOT}/core/wasm_host.c ${ROOT}/core/canvas.c ${ROOT}/core/sketch.c ${ROOT}/core/sounds.c ${ROOT}/core/source.c ${ROOT}/core/music_thread.c ${ROOT}/core/squeeze.c ${ROOT}/core/rom.c ${GB} ${W4} ${NES})
target_include_directories(engines PUBLIC ${ROOT}/core
  PRIVATE ${ROOT}/core/shim ${ROOT}/third_party/gnuboy ${ROOT}/third_party/wasm4)
target_compile_definitions(engines PRIVATE RETRO_GO=1 SAMPLE_RATE=32000)
target_compile_options(engines PRIVATE -sUSE_ZLIB=1)
target_link_libraries(engines PUBLIC wamr foil_rust)

file(GLOB_RECURSE LVGL_SRC ${LVGL_DIR}/src/*.c)
add_library(lvgl STATIC ${LVGL_SRC} ${ROOT}/core/redraw.c)
target_link_options(lvgl INTERFACE -Wl,--wrap=lv_display_send_event -Wl,--wrap=lv_image_set_scale -Wl,--wrap=lv_obj_update_layout -Wl,--wrap=lv_obj_readjust_scroll -Wl,--wrap=lv_obj_scrollbar_invalidate -Wl,--wrap=lv_obj_get_style_prop)
set_source_files_properties(${LVGL_DIR}/src/core/lv_obj_pos.c PROPERTIES COMPILE_DEFINITIONS lv_obj_tree_walk=foil_no_blur)
target_include_directories(lvgl PUBLIC ${LVGL_DIR} ${ROOT}/ports/host)
target_compile_definitions(lvgl PUBLIC LV_CONF_INCLUDE_SIMPLE)

file(GLOB ASSETS ${ROOT}/ui/assets/*.c)
file(GLOB UI ${ROOT}/core/ui*.c)
list(APPEND UI ${ROOT}/core/round_glass.c ${ROOT}/core/fingers.c ${ROOT}/core/own.c ${ROOT}/core/ha.c ${ROOT}/core/photo.c ${ROOT}/core/gif.c ${ROOT}/core/backdrop.c ${ROOT}/core/share.c ${ROOT}/core/hangul.c ${ROOT}/core/recorder.c ${ROOT}/core/chime.c ${ROOT}/core/zones.c ${ROOT}/core/chats.c)
# Posters. The page has no hub of its own, so core/hub_art.c stays out like core/hub.c.
include(${ROOT}/ports/libwebp.cmake)
include(${ROOT}/ports/opus.cmake)
# The shell is the recorded one (shell.c); the terminal and the session are the real code.
add_executable(foil main.c ${UI} ${ROOT}/core/play.c ${ROOT}/core/sitting.c ${ROOT}/core/slow.c ${ROOT}/core/pad.c ${ROOT}/core/glass.c ${ROOT}/core/widget.c ${ROOT}/core/library.c ${ROOT}/core/carry.c ${ROOT}/core/clean.c ${ROOT}/core/ink.c ${ROOT}/core/assets.c ${ROOT}/core/world.c ${ROOT}/core/weather.c ${ROOT}/core/art.c ${ROOT}/core/shrink.c ${ROOT}/core/card.c ${ROOT}/core/cat_picture.c ${ROOT}/core/banner.c ${LIBWEBP_SRC}
  ${ROOT}/core/music.c ${ROOT}/core/music_play.c ${ROOT}/core/music_files.c ${ROOT}/core/music_opus.c ${OPUS_SRC} ${ROOT}/core/hub_feed.c ${ROOT}/core/radio.c ${ROOT}/core/radio_find.c ${ROOT}/tests/fake_rows.c net.c
  ${ROOT}/core/term.c ${ROOT}/core/shell.c ${ROOT}/core/ed25519.c ${ROOT}/ports/shell_canned.c shell.c
  ${ASSETS} ${FOIL_EXTRA})
target_compile_definitions(foil PRIVATE FOIL_TABLET=1)
target_link_libraries(foil foil_rust engines lvgl)
include(${ROOT}/ports/pack.cmake)
foil_pack(PACKED)
target_link_options(foil PRIVATE -sUSE_ZLIB=1 -sPTHREAD_POOL_SIZE=5 -sINITIAL_MEMORY=134217728 -sSTACK_SIZE=1048576
  -sEXPORTED_RUNTIME_METHODS=HEAPU8,HEAP16,UTF8ToString -sEXPORTED_FUNCTIONS=_main,_malloc
  "--embed-file=${PACKED}/foil_bold.otf.lz@/assets/foil_bold.otf.lz"
  "--embed-file=${PACKED}/foil_more.ttf.lz@/assets/foil_more.ttf.lz"
  "--embed-file=${PACKED}/icons.bin.lz@/assets/icons.bin.lz"
  "--embed-file=${PACKED}/icons_sys.bin.lz@/assets/icons_sys.bin.lz"
  "--embed-file=${PACKED}/faces.bin.lz@/assets/faces.bin.lz"
  "--embed-file=${PACKED}/world.ink@/assets/world.ink"
  "--preload-file=${FOIL_GAMES}/games@/data/games")
