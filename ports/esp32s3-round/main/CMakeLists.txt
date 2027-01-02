# The shared code calls into this component for its port, and nothing else here names net.c.
idf_component_register(SRCS main.c board.c fell.c card.c guarded.c net.c blue.c shell.c ../../shell_libssh2.c INCLUDE_DIRS . WHOLE_ARCHIVE
  REQUIRES foil esp_lcd esp_driver_i2c esp_driver_i2s esp_driver_gpio esp_driver_spi
           esp_driver_usb_serial_jtag fatfs esp_driver_sdmmc sdmmc wear_levelling esp_timer spi_flash pthread esp_hw_support vfs
           esp_wifi esp_netif esp_event nvs_flash bt esp_http_server esp_http_client mbedtls lwip libssh2)
# What mixes and sends pictures is worth its size in speed; the rest is built small.
set_source_files_properties(board.c PROPERTIES COMPILE_OPTIONS "-O2")
# Until a screen opens a session nothing names the shell, and the linker would leave all
# of it out; this keeps it in so that the build shows what it costs.
target_link_libraries(${COMPONENT_LIB} INTERFACE "")
# fell.c looks at a crash before the system does.
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=esp_panic_handler")

# File transfer over USB is its own component, in the build unless -DFOIL_MTP=0 (../mtp).
idf_build_get_property(parts BUILD_COMPONENTS)
if(foil_mtp IN_LIST parts)
  idf_component_optional_requires(PRIVATE foil_mtp)
  target_compile_definitions(${COMPONENT_LIB} PRIVATE FOIL_MTP=1)
endif()
# net.c sends the greeting of a secure line.
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=mbedtls_net_send")
