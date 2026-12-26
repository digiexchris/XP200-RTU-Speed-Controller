# SPDX-License-Identifier: MIT

cmake_minimum_required(VERSION 3.28.0)

# The firmware's own pins and serial port.
set(EXTRA_DTC_OVERLAY_FILE ${CMAKE_CURRENT_LIST_DIR}/../../boards/esp32s3_devkitc_procpu.overlay)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(qemu_test)

target_include_directories(app PRIVATE ../../src)
target_sources(app PRIVATE src/main.cpp ../../src/modbus/modbusprotocol.cpp
	../../src/control/drive.cpp ../../src/control/settings.cpp ../../src/machine/machine.cpp)
