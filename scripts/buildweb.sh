#!/bin/sh
# SPDX-License-Identifier: MIT
# Builds the version with the web page.
#   scripts/buildweb.sh BOARD   for an ESP32-S3 board, such as esp32s3_rs485_can/esp32s3/procpu
#   scripts/buildweb.sh         for this computer, to look at the page without any hardware
set -e
cd "$(dirname "$0")/.."

board=${1:-native_sim}
case $board in
native_sim)
	west build -p auto -b native_sim -d build/web_native_sim . -- \
		"-DEXTRA_CONF_FILE=web/web.conf;web/native_sim.conf" -DEXTRA_DTC_OVERLAY_FILE=web/native_sim.overlay
	echo "Start build/web_native_sim/zephyr/zephyr.exe, then scripts/drivesimulator.py --serial with the uart2 port that it names, and open http://localhost:8080"
	;;
*esp32s3*)
	# With --sysbuild, an option without the name of its program would go to MCUboot too.
	app=$(basename "$PWD")
	name=$(echo "$board" | cut -d/ -f1)
	build=build/web_$name
	firmware=$build/spindle-panel-$name.bin
	west build -p auto --sysbuild -b "$board" -d "$build" . -- "-DBOARD_ROOT=$PWD" \
		"-D${app}_EXTRA_CONF_FILE=$PWD/web/web.conf;$PWD/web/esp32s3.conf" \
		-DSB_CONFIG_BOOTLOADER_MCUBOOT=y -DSB_CONFIG_BOOT_SIGNATURE_TYPE_NONE=y
	# Zephyr calls it "signed", but it only has a checksum: anyone may install their own firmware.
	cp "$build/$app/zephyr/zephyr.signed.bin" "$firmware"
	echo "The first time, flash both over USB, from outside the container:"
	echo "  esptool --chip esp32s3 write-flash 0x0 $build/mcuboot/zephyr/zephyr.bin 0x20000 $firmware"
	echo "After that, install $firmware on the web page."
	;;
*)
	echo "There is no web version for $board" >&2
	exit 1
	;;
esac
