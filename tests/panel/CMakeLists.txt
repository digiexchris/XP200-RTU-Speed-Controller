# SPDX-License-Identifier: MIT

cmake_minimum_required(VERSION 3.28.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(panel_test)

target_include_directories(app PRIVATE ../../src)
target_sources(app PRIVATE src/main.cpp src/gpiopanel.cpp src/fakes.c ../../src/panel/panel.cpp ../../src/panel/gpiopanel.cpp)
