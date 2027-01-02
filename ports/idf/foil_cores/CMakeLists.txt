# The larger consoles (ports/cores.cmake), each as a file of its own that the system reads only while one of its
# games is open: build/cores/<name>.core (tools/core_file.py, core/core_file.h). None of them is in the firmware.
# On a board that cannot run such a file this is empty.
get_filename_component(ROOT ${CMAKE_CURRENT_LIST_DIR}/../../.. ABSOLUTE)
idf_build_get_property(target IDF_TARGET)
if(target STREQUAL "esp32p4")
  # It may lie anywhere, so all it says about where is said from where it stands.
  set(compile -mcmodel=medany -mno-save-restore)
  set(link "-mabi=ilp32f -march=rv32imafc_zicsr_zifencei_zaamo_zalrsc_xesploop_xespv")
elseif(target STREQUAL "esp32s3")
  set(compile -mtext-section-literals)
  set(link "-mlongcalls")
else()
  idf_component_register()
  return()
endif()

if(NOT CMAKE_BUILD_EARLY_EXPANSION)
  include(${ROOT}/ports/cores.cmake)
  foil_cores(CORES)
endif()
idf_component_register(SRCS ${CORES} PRIV_INCLUDE_DIRS ${ROOT}/core)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-format-truncation -O2 ${compile})

set(place ${CMAKE_BINARY_DIR}/cores)
file(MAKE_DIRECTORY ${place})
set(files)
function(foil_core_file name)
  list(JOIN ARGN "," engines)
  add_custom_command(OUTPUT ${place}/${name}.core
    COMMAND python3 ${ROOT}/tools/core_file.py ${place}/${name}.core --chip ${target} --cc ${CMAKE_C_COMPILER}
      "--flags=${link}" --names ${engines} $<TARGET_FILE:${COMPONENT_LIB}>
    DEPENDS ${COMPONENT_LIB} ${ROOT}/tools/core_file.py ${ROOT}/core/core_host.h VERBATIM)
  set(files ${files} ${place}/${name}.core PARENT_SCOPE)
endfunction()
foil_core_file(gba foil_engine_gba)
foil_core_file(pce foil_engine_pce)
foil_core_file(lynx foil_engine_lynx)
if(EXISTS ${ROOT}/third_party/private/engine_snes.c)
  foil_core_file(snes foil_engine_snes)
endif()
if(EXISTS ${ROOT}/third_party/private/engine_sms.c)
  foil_core_file(sms foil_engine_sms foil_engine_gg)
endif()
add_custom_target(foil_core_files ALL DEPENDS ${files})
