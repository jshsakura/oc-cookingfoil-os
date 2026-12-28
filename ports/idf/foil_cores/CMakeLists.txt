# The engines for the tablet alone (ports/cores.cmake). On any other board this is empty.
get_filename_component(ROOT ${CMAKE_CURRENT_LIST_DIR}/../../.. ABSOLUTE)
idf_build_get_property(target IDF_TARGET)
if(NOT target STREQUAL "esp32p4")
  idf_component_register()
  return()
endif()

if(NOT CMAKE_BUILD_EARLY_EXPANSION)
  include(${ROOT}/ports/cores.cmake)
  foil_cores(CORES)
endif()
# What the cores keep between frames lies in the large memory (linker.lf): of the chip's own
# there is little, and it would be gone even while no game runs.
idf_component_register(SRCS ${CORES} PRIV_INCLUDE_DIRS ${ROOT}/core LDFRAGMENTS linker.lf)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-format-truncation)
# They read games and take memory through foil, which in turn lists them.
idf_component_get_property(foil foil COMPONENT_LIB)
target_link_libraries(${COMPONENT_LIB} INTERFACE ${foil})
