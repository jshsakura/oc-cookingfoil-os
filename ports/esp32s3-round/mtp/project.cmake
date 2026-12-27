# File transfer over USB (MTP), in every build but one made with -DFOIL_MTP=0.
# Included by ../CMakeLists.txt before IDF's project file.
#
#   tools/fetch_mtp.sh                                   once: TinyUSB into .deps
#   idf.py -B <folder of its own> build
#
# Such a build keeps its settings in its own folder, so the sdkconfig beside the sources
# stays what the plain build made it.
get_filename_component(FOIL_ROOT ${CMAKE_CURRENT_LIST_DIR}/../../.. ABSOLUTE)
if(NOT EXISTS ${FOIL_ROOT}/.deps/tinyusb/src/class/mtp/mtp_device.c)
  message(FATAL_ERROR "Run tools/fetch_mtp.sh first")
endif()
list(APPEND EXTRA_COMPONENT_DIRS ${CMAKE_CURRENT_LIST_DIR}/foil_mtp ${FOIL_ROOT}/.deps/tinyusb)
set(SDKCONFIG ${CMAKE_BINARY_DIR}/sdkconfig)
set(SDKCONFIG_DEFAULTS "${CMAKE_CURRENT_LIST_DIR}/../sdkconfig.defaults;${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults")
