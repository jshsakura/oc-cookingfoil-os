# The WebP decoder, from the checkout tools/fetch.sh makes. Every build includes this file
# so the three of them decode with the same code. Sets LIBWEBP_SRC, to be compiled beside core/art.c.
if(NOT LIBWEBP_DIR)
  get_filename_component(LIBWEBP_DIR ${CMAKE_CURRENT_LIST_DIR}/../.deps/libwebp ABSOLUTE)
endif()
if(NOT EXISTS ${LIBWEBP_DIR}/src/webp/decode.h)
  message(FATAL_ERROR "Run tools/fetch.sh first: no libwebp in ${LIBWEBP_DIR}")
endif()
file(GLOB LIBWEBP_SRC ${LIBWEBP_DIR}/src/dec/*.c ${LIBWEBP_DIR}/src/dsp/*.c ${LIBWEBP_DIR}/src/utils/*.c)
# Nothing here ever writes a WebP: the encoder's half of dsp and utils stays out. The files
# for other processors are kept, they compile to nothing where their instructions are absent.
list(FILTER LIBWEBP_SRC EXCLUDE REGEX "/dsp/(enc|cost|ssim|lossless_enc)[a-z0-9_]*\\.c$")
list(FILTER LIBWEBP_SRC EXCLUDE REGEX "/utils/(bit_writer|huffman_encode|quant_levels)_utils\\.c$")
# The library names its own files from its top folder; core/art.c asks for "webp/decode.h".
# Posters are scaled by core/art.c, so the library's own scaler is left out.
set_source_files_properties(${LIBWEBP_SRC} PROPERTIES INCLUDE_DIRECTORIES ${LIBWEBP_DIR}
  COMPILE_DEFINITIONS WEBP_REDUCE_SIZE COMPILE_OPTIONS "-w")
foreach(user art cat_picture banner ui_face_art)
  get_filename_component(LIBWEBP_USER ${CMAKE_CURRENT_LIST_DIR}/../core/${user}.c ABSOLUTE)
  set_source_files_properties(${LIBWEBP_USER} PROPERTIES INCLUDE_DIRECTORIES ${LIBWEBP_DIR}/src)
endforeach()
