# After project(). The system's lock of the bus the glass hangs on forgets whoever asks for it while its interrupt is
# on the way out: the one that asks saw work going on and waits, the interrupt saw nobody waiting and leaves, and the
# picture stands for good. (ESP-IDF 6.0.2, bg_exit_core: without an owner it looks at the requests and not at the
# locks.) The moment the last request is taken off is the one both sides agree on, so a lock seen there is made the
# owner, and the way out wakes it as it does any other. A copy with that added takes the file's place.
idf_component_get_property(lib esp_hw_support COMPONENT_LIB)
idf_component_get_property(dir esp_hw_support COMPONENT_DIR)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${dir}/spi_bus_lock.c)
file(READ ${dir}/spi_bus_lock.c LOCK)
set(was "        finished = (status == 0);\n")
set(now "${was}        if (!lock->acquiring_dev && (status & LOCK_MASK) && !(status & BG_MASK)) {
            spi_bus_lock_dev_t *waiting;
            schedule_core(lock, status, &waiting);
        }\n")
string(REPLACE "${was}" "${now}" LOCK_NOW "${LOCK}")
string(LENGTH "${LOCK}" before)
string(LENGTH "${LOCK_NOW}" after)
string(LENGTH "${was}" a)
string(LENGTH "${now}" b)
math(EXPR once "${before} + ${b} - ${a}")
if(NOT after EQUAL once)
  message(FATAL_ERROR "spi_bus_lock.c is not the one bus_lock.cmake knows: see whether it still needs this")
endif()
file(CONFIGURE OUTPUT ${CMAKE_BINARY_DIR}/spi_bus_lock.c CONTENT "${LOCK_NOW}" @ONLY)
get_target_property(sources ${lib} SOURCES)
list(FILTER sources EXCLUDE REGEX "spi_bus_lock\\.c$")
set_target_properties(${lib} PROPERTIES SOURCES "${sources}")
target_sources(${lib} PRIVATE ${CMAKE_BINARY_DIR}/spi_bus_lock.c)
