# The shared code calls into this component for its port, and nothing else here names net.c.
idf_component_register(SRCS main.c board.c net.c blue.c shell.c ../../shell_libssh2.c INCLUDE_DIRS . WHOLE_ARCHIVE
  REQUIRES foil esp_lcd esp_driver_i2c esp_driver_i2s esp_driver_gpio esp_driver_spi
           esp_driver_usb_serial_jtag fatfs wear_levelling esp_timer pthread esp_hw_support vfs
           esp_wifi esp_netif esp_event nvs_flash bt esp_http_server esp_http_client mbedtls lwip libssh2)
# Until a screen opens a session nothing names the shell, and the linker would leave all
# of it out; this keeps it in so that the build shows what it costs.
target_link_libraries(${COMPONENT_LIB} INTERFACE "")

# File transfer over USB is its own component, in the build only with -DFOIL_MTP=1 (../mtp).
idf_build_get_property(parts BUILD_COMPONENTS)
if(foil_mtp IN_LIST parts)
  idf_component_optional_requires(PRIVATE foil_mtp)
  target_compile_definitions(${COMPONENT_LIB} PRIVATE FOIL_MTP=1)
endif()
