# After project(): the fonts and icons go behind the image each time it is made.
idf_build_get_property(tail FOIL_TAIL)
idf_build_get_property(python PYTHON)
list(POP_FRONT tail tool)
add_custom_command(TARGET gen_project_binary POST_BUILD
  COMMAND ${python} ${tool} ${CMAKE_BINARY_DIR}/${PROJECT_NAME}.bin ${tail} VERBATIM)
