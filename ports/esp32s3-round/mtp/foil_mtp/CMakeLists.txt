# File transfer over USB. In the build only with -DFOIL_MTP=1 (../project.cmake).
idf_component_register(SRCS mtp_store.c mtp_usb.c INCLUDE_DIRS .
  PRIV_REQUIRES tinyusb foil esp_hw_support esp_timer)

# TinyUSB looks for tusb_config.h on its own include path.
idf_component_get_property(tinyusb_lib tinyusb COMPONENT_LIB)
target_include_directories(${tinyusb_lib} PRIVATE ${CMAKE_CURRENT_LIST_DIR})

# -DFOIL_MTP=boot: the file device from power on, with no serial line at all.
if(FOIL_MTP STREQUAL "boot")
  target_compile_definitions(${COMPONENT_LIB} PUBLIC FOIL_MTP_AT_BOOT=1)
endif()
