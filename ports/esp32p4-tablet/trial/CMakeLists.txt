# Tries the board itself from memory, with nothing written anywhere: not to the flash chip,
# not to an SD card. Built like any project, loaded with trial/run.py.
cmake_minimum_required(VERSION 3.16)
set(FOIL_TRIAL 1)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(trial)
