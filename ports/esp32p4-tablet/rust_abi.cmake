# cmake -DLIB=... -DAR=... -P rust_abi.cmake
# Rust's ready-made core for this chip carries a few helpers written in C, and those were
# compiled for a chip without a float unit: the linker takes none of them. The compiler's own
# library has every one, so they are taken out. What Rust itself made ends in .rcgu.o.
execute_process(COMMAND ${AR} t ${LIB} OUTPUT_VARIABLE members OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
string(REPLACE "\n" ";" members "${members}")
list(FILTER members EXCLUDE REGEX "\\.rcgu\\.o$")
if(members)
  execute_process(COMMAND ${AR} d ${LIB} ${members} COMMAND_ERROR_IS_FATAL ANY)
endif()
