# SPDX-License-Identifier: MIT

# The panel's own code with a simulated drive and the computer's network, to test the page
# in a browser: tests/page/test_browser.py.

cmake_minimum_required(VERSION 3.28.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(page_app)

target_include_directories(app PRIVATE ../../../src)
file(GLOB sources ../../../src/service/*.cpp ../../../src/control/*.cpp)
list(FILTER sources EXCLUDE REGEX "console.cpp")
target_sources(app PRIVATE src/main.cpp ${sources} ../../../src/machine/machine.cpp ../../../src/panel/panel.cpp ../../../src/display/screen.cpp)
include(../../../src/web/web.cmake)
