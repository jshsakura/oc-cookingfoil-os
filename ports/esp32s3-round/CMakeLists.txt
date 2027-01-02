cmake_minimum_required(VERSION 3.16)
set(EXTRA_COMPONENT_DIRS ${CMAKE_CURRENT_LIST_DIR}/../idf)
include(${CMAKE_CURRENT_LIST_DIR}/../idf/exfat.cmake)
# File transfer over USB; -DFOIL_MTP=0 leaves it out.
if(NOT DEFINED FOIL_MTP)
  set(FOIL_MTP 1)
endif()
if(FOIL_MTP)
  include(${CMAKE_CURRENT_LIST_DIR}/mtp/project.cmake)
endif()
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# The image is given to others: it does not say whose machine it was built on.
idf_build_set_property(COMPILE_OPTIONS "-ffile-prefix-map=$ENV{HOME}=~" APPEND)
project(cookingfoil)
include(${CMAKE_CURRENT_LIST_DIR}/../idf/tail.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/../idf/bus_lock.cmake)

# The whole build is made small; these are the files where the time goes.
function(fast component)
  idf_component_get_property(lib ${component} COMPONENT_LIB)
  idf_component_get_property(dir ${component} COMPONENT_DIR)
  foreach(pattern ${ARGN})
    file(GLOB_RECURSE files ${dir}/${pattern})
    set_property(SOURCE ${files} TARGET_DIRECTORY ${lib} APPEND PROPERTY COMPILE_OPTIONS -O2)
  endforeach()
endfunction()
set(ROOT ../../..)
fast(foil ${ROOT}/third_party/gnuboy/*.c ${ROOT}/third_party/nofrendo/*.c ${ROOT}/third_party/wasm4/*.c
  ${ROOT}/.deps/wamr/core/iwasm/interpreter/wasm_interp_fast.c ${ROOT}/.deps/libwebp/src/*.c
  ${ROOT}/core/round_glass.c ${ROOT}/core/ui_app_disc.c ${ROOT}/core/ui_app_dial.c ${ROOT}/core/ui_speaker.c ${ROOT}/core/cat_picture.c ${ROOT}/core/backdrop.c ${ROOT}/core/gif.c
  ${ROOT}/core/play.c ${ROOT}/core/sitting.c ${ROOT}/core/glass.c ${ROOT}/core/engine*.c ${ROOT}/core/canvas.c ${ROOT}/core/sketch.c ${ROOT}/core/seen.c ${ROOT}/core/ui_face_art.c ${ROOT}/core/sounds.c ${ROOT}/core/ink.c ${ROOT}/core/wasm_host.c)
fast(main board.c)
fast(lvgl__lvgl src/draw/sw/*.c src/draw/lv_draw*.c src/core/lv_refr.c src/core/lv_obj_style.c src/core/lv_obj_pos.c src/core/lv_obj_tree.c
  src/core/lv_obj.c src/core/lv_obj_event.c src/core/lv_obj_draw.c src/core/lv_obj_scroll.c src/misc/lv_event.c src/misc/lv_style.c src/misc/lv_utils.c
  src/misc/lv_ll.c src/misc/lv_array.c src/misc/cache/*.c src/widgets/label/*.c src/widgets/image/*.c
  src/misc/lv_area.c src/misc/lv_color*.c src/misc/lv_text.c src/misc/lv_circle_buf.c src/font/*.c src/libs/tiny_ttf/*.c src/stdlib/*.c)

# core/redraw.c: no look through the whole page after every change.
idf_component_get_property(lvgl_lib lvgl__lvgl COMPONENT_LIB)
idf_component_get_property(lvgl_dir lvgl__lvgl COMPONENT_DIR)
set_property(SOURCE ${lvgl_dir}/src/core/lv_obj_pos.c TARGET_DIRECTORY ${lvgl_lib} APPEND PROPERTY COMPILE_DEFINITIONS lv_obj_tree_walk=foil_no_blur)
