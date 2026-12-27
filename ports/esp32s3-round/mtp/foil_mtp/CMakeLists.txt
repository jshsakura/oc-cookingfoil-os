# File transfer over USB. Left out with -DFOIL_MTP=0 (../project.cmake).
idf_component_register(SRCS mtp_store.c mtp_usb.c INCLUDE_DIRS .
  PRIV_REQUIRES tinyusb foil hal esp_hal_usb esp_system esp_hw_support esp_timer)

# TinyUSB looks for tusb_config.h on its own include path.
idf_component_get_property(tinyusb_lib tinyusb COMPONENT_LIB)
target_include_directories(${tinyusb_lib} PRIVATE ${CMAKE_CURRENT_LIST_DIR})
