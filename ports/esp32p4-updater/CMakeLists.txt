cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(COMPILE_OPTIONS "-ffile-prefix-map=$ENV{HOME}=~" APPEND)
project(cookingfoil_updater)
