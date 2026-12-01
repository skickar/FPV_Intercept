# Display and touch bring-up for the Waveshare boards, without the receiver.
# Builds with a stock ESP-IDF 5.5 or later; not a release image.
cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(MINIMAL_BUILD ON)
project(fpv_bringup)
