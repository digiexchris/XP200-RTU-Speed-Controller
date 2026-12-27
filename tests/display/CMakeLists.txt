# SPDX-License-Identifier: MIT

cmake_minimum_required(VERSION 3.28.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(display_test)

target_include_directories(app PRIVATE ../../src)
target_sources(app PRIVATE src/main.cpp src/displaytask.cpp src/fakedisplay.c ../../src/display/screen.cpp ../../src/display/displaytask.cpp ../../src/machine/machine.cpp
	../../src/service/networkstatus.cpp ../../src/service/sink.cpp)
