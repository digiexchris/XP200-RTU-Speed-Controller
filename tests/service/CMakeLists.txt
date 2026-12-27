# SPDX-License-Identifier: MIT

cmake_minimum_required(VERSION 3.28.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(service_test)

target_include_directories(app PRIVATE ../../src)
target_sources(app PRIVATE src/permit.cpp src/session.cpp src/commands.cpp src/saving.cpp src/settings.cpp src/textbuffer.cpp src/gears.cpp src/site.cpp src/networkplan.cpp src/networklist.cpp
	../../src/control/permit.cpp ../../src/control/settings.cpp
	../../src/machine/machine.cpp ../../src/service/session.cpp ../../src/service/networkstatus.cpp ../../src/service/preferences.cpp ../../src/service/site.cpp ../../src/service/networkplan.cpp ../../src/service/networklist.cpp
	../../src/service/commands.cpp ../../src/service/exchange.cpp ../../src/service/gears.cpp ../../src/service/parameters.cpp ../../src/service/saving.cpp
	../../src/service/sink.cpp ../../src/service/words.cpp ../../src/display/screen.cpp)
