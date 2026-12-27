# SPDX-License-Identifier: MIT

cmake_minimum_required(VERSION 3.28.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(web_test)

target_include_directories(app PRIVATE ../../src)
target_sources(app PRIVATE src/main.cpp src/server.cpp src/webtask.cpp
	../../src/control/drive.cpp ../../src/control/permit.cpp ../../src/control/settings.cpp
	../../src/display/screen.cpp ../../src/machine/machine.cpp ../../src/panel/panel.cpp
	../../src/service/commands.cpp ../../src/service/drivetask.cpp ../../src/service/exchange.cpp ../../src/service/networkstatus.cpp ../../src/service/gears.cpp ../../src/service/networklist.cpp ../../src/service/networkplan.cpp
	../../src/service/parameters.cpp ../../src/service/port.cpp ../../src/service/preferences.cpp ../../src/service/saving.cpp ../../src/service/session.cpp
	../../src/service/sink.cpp ../../src/service/site.cpp ../../src/service/station.cpp ../../src/service/words.cpp)
include(../../src/web/web.cmake)
zephyr_ld_options(-Wl,--wrap=sys_reboot)
# Spindle::Network::Start and Update
zephyr_ld_options(-Wl,--wrap=_ZN7Spindle7Network5StartERKNS_11PreferencesE)
zephyr_ld_options(-Wl,--wrap=_ZN7Spindle7Network6UpdateEbj)
