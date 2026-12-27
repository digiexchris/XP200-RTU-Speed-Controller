# SPDX-License-Identifier: MIT

cmake_minimum_required(VERSION 3.28.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(station_test)

target_include_directories(app PRIVATE ../../src)
target_sources(app PRIVATE src/main.cpp src/console.cpp
	../../src/control/drive.cpp ../../src/control/permit.cpp ../../src/control/settings.cpp
	../../src/display/screen.cpp ../../src/machine/machine.cpp ../../src/panel/panel.cpp
	../../src/service/commands.cpp ../../src/service/console.cpp ../../src/service/exchange.cpp ../../src/service/parameters.cpp
	../../src/service/saving.cpp ../../src/service/drivetask.cpp ../../src/service/networkstatus.cpp ../../src/service/gears.cpp ../../src/service/port.cpp
	../../src/service/sink.cpp ../../src/service/words.cpp ../../src/service/station.cpp)
