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
  set(wamr_includes ${IWASM_DIR}/include ${UTILS_SHARED_DIR} ${PLATFORM_SHARED_DIR}
      ${PLATFORM_SHARED_DIR}/../include ${IWASM_COMMON_DIR})
endif()

idf_component_register(
  SRCS ${CORE} ${ASSETS} ${GB} ${W4} ${NES} ${WAMR} ${LIBWEBP_SRC}
  INCLUDE_DIRS ${ROOT}/core
  PRIV_INCLUDE_DIRS ${ROOT}/core/shim ${ROOT}/third_party/gnuboy ${ROOT}/third_party/wasm4 ${wamr_includes}
  REQUIRES lvgl pthread esp_timer lwip
  EMBED_FILES ${ROOT}/ui/assets/foil_bold.otf ${ROOT}/ui/assets/foil_more.ttf)

target_compile_definitions(${COMPONENT_LIB} PRIVATE RETRO_GO=1 SAMPLE_RATE=32000)
if(CONFIG_IDF_TARGET_ARCH_XTENSA)
  target_compile_definitions(${COMPONENT_LIB} PRIVATE BUILD_TARGET_XTENSA=1)
endif()
# Outside code is built as its authors wrote it; our own files keep every warning.
set_source_files_properties(${GB} ${W4} ${NES} ${WAMR} ${ASSETS} PROPERTIES COMPILE_OPTIONS "-w")

# Only these files see nofrendo's folder: its config.h shares a name with the runtime's.
set_source_files_properties(${ROOT}/core/engine_nes.c ${NES} PROPERTIES INCLUDE_DIRECTORIES ${ROOT}/third_party/nofrendo)