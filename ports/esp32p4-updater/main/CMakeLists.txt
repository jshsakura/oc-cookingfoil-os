# The updater of the round, without the network that only its first versions needed.
idf_component_register(
  SRCS ../../esp32s3-updater/main/main.c ../../../core/sha256.c
  INCLUDE_DIRS ../../../core
  REQUIRES app_update bootloader_support fatfs esp_partition
)
target_compile_definitions(${COMPONENT_LIB} PRIVATE FOIL_FILES_ONLY)
