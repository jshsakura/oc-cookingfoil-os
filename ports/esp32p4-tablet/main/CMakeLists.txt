# The network and the shell are the round board's, word for word: the radio's own chip is
# reached through the same esp_wifi calls (esp_wifi_remote over esp_hosted).
set(ROUND ../../esp32s3-round/main)
if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/../../../.deps/libsmb2/CMakeLists.txt")
  set(GALLERY_SMB libsmb2)
endif()
idf_component_register(SRCS main.c board.c store.c pad.c usb_pad.c pad_profiles.c gallery_lan.c ${ROUND}/guarded.c ${ROUND}/blue.c ${ROUND}/net.c ${ROUND}/shell.c ../../shell_libssh2.c
  INCLUDE_DIRS . PRIV_INCLUDE_DIRS ${ROUND} WHOLE_ARCHIVE
  REQUIRES foil esp_adc esp_lcd esp_driver_i2c esp_driver_i2s esp_driver_gpio esp_driver_ledc esp_driver_ppa esp_driver_uart
           esp_driver_sdmmc sdmmc esp_mm fatfs wear_levelling spi_flash esp_partition esp_timer pthread esp_hw_support vfs
           esp_wifi esp_netif esp_event nvs_flash esp_http_server esp_http_client mbedtls lwip libssh2 bt espressif__usb ${GALLERY_SMB})
if(GALLERY_SMB AND NOT CMAKE_BUILD_EARLY_EXPANSION)
  target_compile_definitions(${COMPONENT_LIB} PRIVATE GALLERY_SMB=1)
endif()
