# The wear levelling of ESP-IDF as it is, and one call more: wl_erase_block() (erase_block.inc). It has to know where a
# sector really lies, which only the code of the library does, so it is compiled behind the library's own file.
set(from $ENV{IDF_PATH}/components/wear_levelling)
set(both ${CMAKE_CURRENT_BINARY_DIR}/wear_levelling_more.cpp)
file(WRITE ${both}.new "#define protected public\n#include \"${from}/wear_levelling.cpp\"\n#undef protected\n#include \"${CMAKE_CURRENT_LIST_DIR}/erase_block.inc\"\n")
file(COPY_FILE ${both}.new ${both} ONLY_IF_DIFFERENT)
idf_component_register(SRCS ${from}/Partition.cpp ${from}/BDL_Access.cpp ${from}/SPI_Flash.cpp ${from}/WL_Ext_Perf.cpp
    ${from}/WL_Ext_Safe.cpp ${from}/WL_Flash.cpp ${from}/crc32.cpp ${from}/wl_blockdev.cpp ${both}
  INCLUDE_DIRS ${from}/include include
  PRIV_INCLUDE_DIRS ${from}/private_include ${from}
  REQUIRES esp_partition esp_blockdev
  PRIV_REQUIRES spi_flash)
