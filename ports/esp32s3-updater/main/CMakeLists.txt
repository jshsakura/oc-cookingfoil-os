idf_component_register(
  SRCS main.c ../../../core/sha256.c
  INCLUDE_DIRS ../../../core
  REQUIRES esp_wifi esp_netif esp_event nvs_flash esp_http_client app_update bootloader_support fatfs mbedtls esp_partition
)
