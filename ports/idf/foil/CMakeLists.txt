# Everything that is the same on every Espressif board: the interface, the engines and
# the WebAssembly runtime. A board adds its own `main` beside this.
get_filename_component(ROOT ${CMAKE_CURRENT_LIST_DIR}/../../.. ABSOLUTE)
set(WAMR_ROOT_DIR ${ROOT}/.deps/wamr)

if(NOT CMAKE_BUILD_EARLY_EXPANSION)
  if(NOT EXISTS ${WAMR_ROOT_DIR}/build-scripts/runtime_lib.cmake)
    message(FATAL_ERROR "Run tools/fetch.sh first")
  endif()
  if(CONFIG_IDF_TARGET_ARCH_XTENSA)
    set(WAMR_BUILD_TARGET XTENSA)
  elseif(CONFIG_IDF_TARGET_ESP32P4)
    set(WAMR_BUILD_TARGET RISCV32_ILP32F)
  else()
    set(WAMR_BUILD_TARGET RISCV32_ILP32)
  endif()
  set(WAMR_BUILD_PLATFORM esp-idf)
  set(CMAKE_BUILD_TYPE Release)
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
  # A program that never comes back is ended after so many instructions. The round board has no time to count them.
  if(CONFIG_IDF_TARGET_ESP32P4)
    set(WAMR_BUILD_INSTRUCTION_METERING 1)
  endif()
  include(${WAMR_ROOT_DIR}/build-scripts/runtime_lib.cmake)
  set(WAMR ${WAMR_RUNTIME_LIB_SOURCE} ${PLATFORM_SHARED_SOURCE})
  list(REMOVE_DUPLICATES WAMR)
  # File and socket glue serves only WASI, which cartridges do not get.
  list(FILTER WAMR EXCLUDE REGEX "espidf_(file|socket)\\.c$")
  file(GLOB GB ${ROOT}/third_party/gnuboy/*.c)
  file(GLOB W4 ${ROOT}/third_party/wasm4/*.c)
  file(GLOB NES ${ROOT}/third_party/nofrendo/*.c ${ROOT}/third_party/nofrendo/nes/*.c ${ROOT}/third_party/nofrendo/mappers/*.c)
  file(GLOB ASSETS CONFIGURE_DEPENDS ${ROOT}/ui/assets/*.c)
  file(GLOB CORE CONFIGURE_DEPENDS ${ROOT}/core/*.c)
  # The WebP decoder for posters; core/art.c is its only user.
  include(${ROOT}/ports/libwebp.cmake)
  # Songs in Opus; core/music_opus.c is its only user.
  include(${ROOT}/ports/opus.cmake)
  include(${ROOT}/ports/pack.cmake)
  foil_pack(PACKED)
  set(wamr_includes ${IWASM_DIR}/include ${UTILS_SHARED_DIR} ${PLATFORM_SHARED_DIR}
      ${PLATFORM_SHARED_DIR}/../include ${IWASM_COMMON_DIR})
endif()

# What only the tablet draws, and its larger consoles (ports/idf/foil_cores), as far as their terms let them be given
# away with it: the GPL 2 or later (gba, pce) and the one of zlib (lynx). The rest are files for the one who has them.
idf_build_get_property(target IDF_TARGET)
if(target STREQUAL "esp32p4")
  set(OWN "${PACKED}/icons_sys.bin.lz;${PACKED}/faces.bin.lz;")
  foreach(core gba pce lynx)
    string(APPEND OWN "${CMAKE_BINARY_DIR}/cores/${core}.core;")
  endforeach()
endif()

idf_component_register(
  SRCS assets_idf.c update_idf.c code_idf.c ${CORE} ${ASSETS} ${GB} ${W4} ${NES} ${WAMR} ${LIBWEBP_SRC} ${OPUS_SRC}
  INCLUDE_DIRS ${ROOT}/core
  PRIV_INCLUDE_DIRS ${ROOT}/core/shim ${ROOT}/third_party/gnuboy ${ROOT}/third_party/wasm4 ${wamr_includes}
  REQUIRES lvgl pthread esp_timer lwip
  PRIV_REQUIRES app_update fatfs bootloader_support esp_partition esp_netif esp_mm)

# They go behind the finished image, whatever board it is for.
idf_build_set_property(FOIL_TAIL "${ROOT}/tools/tail.py;${PACKED}/foil_bold.otf.lz;${PACKED}/foil_more.ttf.lz;${PACKED}/icons.bin.lz;${OWN}${ROOT}/ui/assets/world.ink")

# core/redraw.c
target_link_options(${COMPONENT_LIB} INTERFACE -Wl,--wrap=lv_display_send_event -Wl,--wrap=lv_image_set_scale -Wl,--wrap=lv_obj_update_layout -Wl,--wrap=lv_obj_readjust_scroll -Wl,--wrap=lv_obj_scrollbar_invalidate -Wl,--wrap=lv_obj_get_style_prop -Wl,--undefined=__wrap_lv_display_send_event -Wl,--undefined=foil_no_blur)

target_compile_definitions(${COMPONENT_LIB} PRIVATE RETRO_GO=1 SAMPLE_RATE=32000)
# Names are cut to the room there is on purpose, and snprintf is how.
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-format-truncation)
if(CONFIG_IDF_TARGET_ARCH_XTENSA)
  target_compile_definitions(${COMPONENT_LIB} PRIVATE BUILD_TARGET_XTENSA=1)
endif()
# Outside code is built as its authors wrote it; our own files keep every warning.
set_source_files_properties(${GB} ${W4} ${NES} ${WAMR} ${ASSETS} PROPERTIES COMPILE_OPTIONS "-w")

# Only these files see nofrendo's folder: its config.h shares a name with the runtime's.
set_source_files_properties(${ROOT}/core/engine_nes.c ${NES} PROPERTIES INCLUDE_DIRECTORIES ${ROOT}/third_party/nofrendo)

include(${ROOT}/ports/rust.cmake)
if(CONFIG_IDF_TARGET_ESP32P4)
  foil_rust(rust TABLET)
  # By these it knows its own firmware on the hub: another board's would not start here.
  target_compile_definitions(${COMPONENT_LIB} PRIVATE FOIL_CORE_FILES=1)
  set_source_files_properties(${ROOT}/core/core_file.c PROPERTIES COMPILE_DEFINITIONS "FOIL_CORES_WITHIN=\"gba.core\",\"pce.core\",\"lynx.core\"")
  # 154.58 x 86.42 mm for 1024 x 600: its dots are not square.
  target_compile_definitions(${COMPONENT_LIB} PRIVATE FOIL_DOT_SHAPE=1048)
  target_compile_definitions(${COMPONENT_LIB} PUBLIC FOIL_TABLET=2 FOIL_BOARD="ws-p4-lcd-7b" FOIL_CHIP="esp32p4")
else()
  foil_rust(rust MUSIC)
  target_compile_definitions(${COMPONENT_LIB} PUBLIC FOIL_MUSIC=1)
  # The 2.16 with its square glass: the port of the round ones, built with -DFOIL_SQUARE=1 and sdkconfig.square.
  if(FOIL_SQUARE)
    target_compile_definitions(${COMPONENT_LIB} PUBLIC FOIL_SQUARE=1 FOIL_BOARD="ws-amoled-216" FOIL_CHIP="esp32s3")
  endif()
endif()
target_link_libraries(${COMPONENT_LIB} INTERFACE foil_rust)
if(rust_plugged)
  set_source_files_properties(${ROOT}/core/core_engine.c PROPERTIES COMPILE_DEFINITIONS "FOIL_PLUGGED=${rust_plugged}")
endif()
# The ones in Rust that become files, beside those of ports/idf/foil_cores.
foreach(core ${rust_filed})
  file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/cores)
  add_custom_target(foil_core_file_${core} ALL
    COMMAND python3 ${ROOT}/tools/core_file.py ${CMAKE_BINARY_DIR}/cores/${core}.core --chip ${target} --cc ${CMAKE_C_COMPILER}
      "--flags=-mabi=ilp32f -march=rv32imafc_zicsr_zifencei_zaamo_zalrsc" --kind core --names foil_core_${core} ${rust}
    DEPENDS foil_rust_build VERBATIM)
endforeach()
# The tablet's screens use what nothing in C does (the banner), so C is looked through again after them.
if(CONFIG_IDF_TARGET_ESP32P4)
  target_link_libraries(foil_rust INTERFACE ${COMPONENT_LIB})
endif()
