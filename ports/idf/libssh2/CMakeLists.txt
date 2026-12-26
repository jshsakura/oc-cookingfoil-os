# libssh2 as its authors wrote it (tools/fetch.sh), on the mbedTLS that IDF brings; what
# the two do not agree on yet is bridged in mbedtls4.h. Only what an interactive session
# needs ends up in the firmware; the linker drops the rest.
get_filename_component(ROOT ${CMAKE_CURRENT_LIST_DIR}/../../.. ABSOLUTE)
set(SSH ${ROOT}/.deps/libssh2)

if(NOT CMAKE_BUILD_EARLY_EXPANSION AND NOT EXISTS ${SSH}/src/session.c)
  message(FATAL_ERROR "Run tools/fetch.sh first")
endif()

set(SRC)
foreach(name agent bcrypt_pbkdf chacha channel cipher-chachapoly comp crypt global hostkey keepalive kex
        knownhost mac mbedtls misc packet pem poly1305 publickey scp session sftp transport userauth
        userauth_kbd_packet version)
  list(APPEND SRC ${SSH}/src/${name}.c)
endforeach()

idf_component_register(SRCS ${SRC} mbedtls4.c INCLUDE_DIRS ${SSH}/include
  PRIV_INCLUDE_DIRS ${SSH}/src ${CMAKE_CURRENT_LIST_DIR} REQUIRES mbedtls lwip)

target_compile_definitions(${COMPONENT_LIB} PRIVATE HAVE_CONFIG_H LIBSSH2_MBEDTLS)
# Outside code is built as its authors wrote it.
target_compile_options(${COMPONENT_LIB} PRIVATE -w -include ${CMAKE_CURRENT_LIST_DIR}/mbedtls4.h)
