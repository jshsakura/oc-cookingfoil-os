cmake_minimum_required(VERSION 3.16)
set(EXTRA_COMPONENT_DIRS ${CMAKE_CURRENT_LIST_DIR}/../idf)
# Cards of 64 GB and more come as exFAT, which the system's FAT driver can read but keeps
# switched off, with no setting for it. Its own copy with that one line changed takes its place.
set(FAT ${CMAKE_BINARY_DIR}/components/fatfs)
if(NOT EXISTS ${FAT}/CMakeLists.txt)
  file(COPY $ENV{IDF_PATH}/components/fatfs DESTINATION ${CMAKE_BINARY_DIR}/components PATTERN test_apps EXCLUDE PATTERN host_test EXCLUDE)
  file(READ ${FAT}/src/ffconf.h FFCONF)
  string(REGEX REPLACE "(#define FF_FS_EXFAT[ \t]+)0" "\\11" FFCONF_NOW "${FFCONF}")
  if(FFCONF_NOW STREQUAL FFCONF)
    message(FATAL_ERROR "exFAT could not be switched on in ffconf.h")
  endif()
  # The code that comes with it asks for this one even when it is off.
  string(PREPEND FFCONF_NOW "#include \"sdkconfig.h\"\n#ifndef CONFIG_FATFS_USE_LABEL\n#define CONFIG_FATFS_USE_LABEL 0\n#endif\n")
  file(WRITE ${FAT}/src/ffconf.h "${FFCONF_NOW}")
endif()
list(APPEND EXTRA_COMPONENT_DIRS ${FAT})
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
  ${ROOT}/core/play.c ${ROOT}/core/glass.c ${ROOT}/core/engine*.c ${ROOT}/core/canvas.c ${ROOT}/core/sounds.c ${ROOT}/core/ink.c ${ROOT}/core/wasm_host.c)
fast(main board.c)
fast(lvgl__lvgl src/draw/sw/*.c src/draw/lv_draw*.c src/core/lv_refr.c src/core/lv_obj_style.c src/core/lv_obj_pos.c src/core/lv_obj_tree.c
  src/misc/lv_area.c src/misc/lv_color*.c src/misc/lv_text.c src/misc/lv_circle_buf.c src/font/*.c src/libs/tiny_ttf/*.c src/stdlib/*.c)
