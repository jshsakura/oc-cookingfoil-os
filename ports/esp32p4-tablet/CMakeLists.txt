cmake_minimum_required(VERSION 3.16)
set(EXTRA_COMPONENT_DIRS ${CMAKE_CURRENT_LIST_DIR}/../idf)
if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/../../.deps/libsmb2/CMakeLists.txt")
  list(APPEND EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../../.deps/libsmb2")
endif()
include(${CMAKE_CURRENT_LIST_DIR}/../idf/exfat.cmake)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# The image is given to others: it does not say whose machine it was built on.
idf_build_set_property(COMPILE_OPTIONS "-ffile-prefix-map=$ENV{HOME}=~" APPEND)
project(cookingfoil)
if(TARGET __idf_libsmb2)
  # WAMR also exports POSIX vector I/O shims. Keep the SMB socket shims private.
  target_compile_definitions(__idf_libsmb2 PRIVATE readv=smb2_local_readv writev=smb2_local_writev)
  target_compile_options(__idf_libsmb2 PRIVATE -Wno-error=implicit-fallthrough -Wno-error=type-limits)
  if(NOT CONFIG_LWIP_IPV6)
    set_property(SOURCE "${CMAKE_CURRENT_LIST_DIR}/../../.deps/libsmb2/lib/socket.c"
      TARGET_DIRECTORY __idf_libsmb2 APPEND PROPERTY COMPILE_OPTIONS
      "-include" "${CMAKE_CURRENT_LIST_DIR}/main/smb_ipv4.h")
  endif()
endif()
include(${CMAKE_CURRENT_LIST_DIR}/../idf/tail.cmake)

# The whole build is made small; these are the files where the time goes. The helpers that make
# every other function shorter would only slow these down.
function(fast component)
  idf_component_get_property(lib ${component} COMPONENT_LIB)
  idf_component_get_property(dir ${component} COMPONENT_DIR)
  foreach(pattern ${ARGN})
    file(GLOB_RECURSE files ${dir}/${pattern})
    set_property(SOURCE ${files} TARGET_DIRECTORY ${lib} APPEND PROPERTY COMPILE_OPTIONS -O2 -mno-save-restore)
  endforeach()
endfunction()
set(ROOT ../../..)
fast(foil ${ROOT}/third_party/gnuboy/*.c ${ROOT}/third_party/nofrendo/*.c ${ROOT}/third_party/wasm4/*.c
  ${ROOT}/.deps/wamr/core/iwasm/interpreter/wasm_interp_fast.c ${ROOT}/.deps/libwebp/src/*.c
  ${ROOT}/core/play.c ${ROOT}/core/sitting.c ${ROOT}/core/glass.c ${ROOT}/core/engine*.c ${ROOT}/core/canvas.c ${ROOT}/core/sketch.c ${ROOT}/core/sounds.c ${ROOT}/core/ink.c ${ROOT}/core/wasm_host.c)
fast(main board.c)
set(T ${ROOT}/third_party)
# The rest of each core runs seldom or, as gpsp/m4a_hle.c, is long and quick enough when small.
fast(foil_cores ${T}/gpsp/cpu.cc ${T}/gpsp/video.cc ${T}/gpsp/gba_memory.c ${T}/gpsp/main.c ${T}/gpsp/sound.c
  ${T}/private/snes9x/cpuexec.c ${T}/private/snes9x/cpuops.c ${T}/private/snes9x/getset.c ${T}/private/snes9x/spc700.c ${T}/private/snes9x/soundux.c ${T}/private/snes9x/tile.c ${T}/private/snes9x/gfx.c
  ${T}/private/snes9x/dma.c
  ${T}/pce-go/gfx.c ${T}/pce-go/psg.c
  ${T}/private/smsplus/cpu/z80.c ${T}/private/smsplus/render.c ${T}/private/smsplus/tms.c ${T}/private/smsplus/memz80.c)
fast(lvgl__lvgl src/draw/sw/*.c src/draw/lv_draw*.c src/core/lv_refr.c src/core/lv_obj_style.c src/core/lv_obj_pos.c src/core/lv_obj_tree.c
  src/misc/lv_area.c src/misc/lv_color*.c src/misc/lv_text.c src/misc/lv_circle_buf.c src/misc/lv_event.c src/misc/lv_array.c src/misc/lv_ll.c src/misc/lv_style.c src/misc/lv_timer.c src/misc/cache/*.c src/display/lv_display.c src/layouts/*.c src/widgets/label/*.c src/widgets/image/*.c src/core/lv_obj.c src/core/lv_obj_event.c src/font/*.c src/libs/tiny_ttf/*.c src/stdlib/*.c)

# core/redraw.c: no look through the whole page after every change.
idf_component_get_property(lvgl_lib lvgl__lvgl COMPONENT_LIB)
idf_component_get_property(lvgl_dir lvgl__lvgl COMPONENT_DIR)
set_property(SOURCE ${lvgl_dir}/src/core/lv_obj_pos.c TARGET_DIRECTORY ${lvgl_lib} APPEND PROPERTY COMPILE_DEFINITIONS lv_obj_tree_walk=foil_no_blur)

# FOIL_BUILD in the environment, such as 12.27-19:54, is shown beside the version.
if(DEFINED ENV{FOIL_BUILD})
  idf_component_get_property(foil_lib foil COMPONENT_LIB)
  set_property(SOURCE ${CMAKE_CURRENT_LIST_DIR}/../../core/ui.c TARGET_DIRECTORY ${foil_lib} APPEND PROPERTY COMPILE_DEFINITIONS "FOIL_BUILD=\"$ENV{FOIL_BUILD}\"")
endif()

# The WebAssembly runtime names memory that code can be written to, which this chip keeps shut.
# It asks for some only for compiled cartridges, and ours are interpreted.
if(NOT CONFIG_HEAP_HAS_EXEC_HEAP)
  idf_component_get_property(foil foil COMPONENT_LIB)
  target_compile_definitions(${foil} PRIVATE MALLOC_CAP_EXEC=0)
endif()

get_target_property(rust_lib foil_rust IMPORTED_LOCATION)
add_custom_target(foil_rust_abi COMMAND ${CMAKE_COMMAND} -DLIB=${rust_lib} -DAR=${CMAKE_AR} -P ${CMAKE_CURRENT_LIST_DIR}/rust_abi.cmake VERBATIM)
add_dependencies(foil_rust_abi foil_rust_build)
idf_build_get_property(elf EXECUTABLE)
add_dependencies(${elf} foil_rust_abi)
