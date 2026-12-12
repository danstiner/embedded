# Unit tests for the SCD4x maintenance state machine (src/sensor/scd4x_model.h).
cmake_minimum_required(VERSION 3.20.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(scd4x_test)

target_include_directories(app PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/../../src/sensor
)

target_sources(app PRIVATE src/main.cpp)
