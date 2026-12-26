#!/bin/sh
# Static analysis of the code that doesn't depend on Zephyr. Needs clang-tidy and
# cppcheck. Neither checks MISRA C++:2023 as such; see "MISRA" in CLAUDE.md.
cd "$(dirname "$0")/.." || exit 1

result=0
# The rest of src/service needs Zephyr.
service=$(ls src/service/*.cpp | grep -v -e port.cpp -e station.cpp -e console.cpp -e drivetask.cpp -e flashstore.cpp)
clang-tidy --quiet src/machine/*.cpp src/control/*.cpp src/panel/panel.cpp src/display/screen.cpp $service -- -std=c++17 -Isrc -Wall -Wextra -Wconversion -Wsign-conversion -Wshadow || result=1
cppcheck --quiet --std=c++17 --language=c++ --enable=all --inconclusive --check-level=exhaustive \
	--suppress=missingIncludeSystem --suppress=unusedFunction --suppress=checkersReport \
	--error-exitcode=1 -Isrc src/machine src/control src/panel/panel.cpp src/display/screen.cpp $service || result=1
exit $result
