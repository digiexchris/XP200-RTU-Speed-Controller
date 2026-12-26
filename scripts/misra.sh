#!/bin/sh
# Checks the code that does not depend on Zephyr against MISRA C++:2023 with CodeQL. Prints one line per finding
# and fails if there are any. CodeQL's licence covers open-source projects only.
cd "$(dirname "$0")/.." || exit 1

# The rest of src/service needs Zephyr.
service=$(ls src/service/*.cpp | grep -v -e port.cpp -e station.cpp -e console.cpp -e drivetask.cpp -e flashstore.cpp | tr '\n' ' ')
out=build/misra
mkdir -p "$out"

codeql database create "$out/db" --overwrite --language=cpp --source-root=. \
	--command="g++ -std=c++17 -Wall -Wextra -Isrc -fsyntax-only src/machine/machine.cpp $(ls src/control/*.cpp | tr '\n' ' ')src/panel/panel.cpp src/display/screen.cpp $service" >"$out/log" 2>&1 &&
	codeql database analyze "$out/db" /opt/codeql-misra/codeql-suites/misra-cpp-default.qls \
		--additional-packs=/opt/codeql-misra --threads=0 --format=csv --output="$out/findings.csv" >>"$out/log" 2>&1 ||
	{ tail -20 "$out/log"; exit 2; }

cat "$out/findings.csv"
test ! -s "$out/findings.csv"
