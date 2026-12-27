# SPDX-License-Identifier: MIT

cmake_minimum_required(VERSION 3.28.0)

message(STATUS "ZEPHYER_BASE: $ENV{ZEPHYR_BASE}")

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# The project's own boards are in boards/.
list(APPEND BOARD_ROOT ${CMAKE_CURRENT_SOURCE_DIR})

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(XP200_RTU_HID)

include_directories(${CMAKE_CURRENT_SOURCE_DIR}/src)
target_sources(app PRIVATE src/main.cpp src/control/drive.cpp src/control/permit.cpp src/control/settings.cpp
	src/display/displaytask.cpp src/display/screen.cpp src/machine/machine.cpp src/modbus/modbusprotocol.cpp src/panel/gpiopanel.cpp src/panel/panel.cpp
	src/service/commands.cpp src/service/drivetask.cpp src/service/exchange.cpp src/service/flashstore.cpp src/service/gears.cpp src/service/networkstatus.cpp src/service/parameters.cpp
	src/service/port.cpp src/service/saving.cpp src/service/sink.cpp src/service/station.cpp src/service/words.cpp)
target_sources_ifdef(CONFIG_SHELL app PRIVATE src/service/console.cpp)
if(CONFIG_PANEL_WEB)
	target_sources(app PRIVATE src/service/networklist.cpp src/service/networkplan.cpp src/service/preferences.cpp src/service/session.cpp src/service/site.cpp)
	include(src/web/web.cmake)
endif()
