set(ROOT ${CMAKE_CURRENT_LIST_DIR}/../../../..)
idf_component_register(SRCS trial.c ../../main/board.c ../../main/store.c INCLUDE_DIRS ../../main ${ROOT}/core
  REQUIRES esp_lcd esp_driver_i2c esp_driver_i2s esp_driver_gpio esp_driver_ledc esp_driver_uart
           esp_driver_sdmmc sdmmc esp_mm fatfs wear_levelling esp_timer esp_hw_support vfs)
