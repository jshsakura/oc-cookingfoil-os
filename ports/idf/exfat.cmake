# Cards of 64 GB and more come as exFAT, which the system's FAT driver can read but keeps
# switched off, with no setting for it. Its own copy with that one line changed takes its place.
set(FAT ${CMAKE_BINARY_DIR}/components/fatfs)
if(NOT EXISTS ${FAT}/CMakeLists.txt)
  file(COPY $ENV{IDF_PATH}/components/fatfs DESTINATION ${CMAKE_BINARY_DIR}/components PATTERN test_apps EXCLUDE PATTERN host_test EXCLUDE)
  file(READ ${FAT}/src/ffconf.h FFCONF)
  string(REGEX REPLACE "(#define FF_FS_EXFAT[ \t]+)0" "\\11" FFCONF_NOW "${FFCONF}")
  if(FFCONF_NOW STREQUAL FFCONF)
    message(FATAL_ERROR "exFAT could not be switched on in ffconf.h")
  endif()
  # The code that comes with it asks for this one even when it is off.
  string(PREPEND FFCONF_NOW "#include \"sdkconfig.h\"\n#ifndef CONFIG_FATFS_USE_LABEL\n#define CONFIG_FATFS_USE_LABEL 0\n#endif\n")
  file(WRITE ${FAT}/src/ffconf.h "${FFCONF_NOW}")
endif()
list(APPEND EXTRA_COMPONENT_DIRS ${FAT})
