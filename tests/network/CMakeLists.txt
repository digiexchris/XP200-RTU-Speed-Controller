# SPDX-License-Identifier: MIT

cmake_minimum_required(VERSION 3.28.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(network_test)

target_include_directories(app PRIVATE ../../src)
target_sources(app PRIVATE src/main.cpp src/fakewifi.c ../../src/web/network.cpp ../../src/service/networkplan.cpp
	../../src/service/networklist.cpp ../../src/service/networkstatus.cpp
	../../src/service/preferences.cpp ../../src/service/gears.cpp ../../src/service/sink.cpp ../../src/service/words.cpp)
