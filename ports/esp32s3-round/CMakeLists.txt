cmake_minimum_required(VERSION 3.16)
set(EXTRA_COMPONENT_DIRS ${CMAKE_CURRENT_LIST_DIR}/../idf)
# -DFOIL_MTP=1 adds file transfer over USB; a build without it is untouched.
if(FOIL_MTP)
  include(${CMAKE_CURRENT_LIST_DIR}/mtp/project.cmake)
endif()
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# The image is given to others: it does not say whose machine it was built on.
idf_build_set_property(COMPILE_OPTIONS "-ffile-prefix-map=$ENV{HOME}=~" APPEND)
project(cookingfoil)
