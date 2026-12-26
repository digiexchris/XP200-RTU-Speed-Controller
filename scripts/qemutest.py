#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Tests the Modbus code on the emulated ESP32-S3, against the simulated drive.

Builds tests/qemu, runs it, and fails if any test does. With --firmware it runs the
panel's firmware instead, until you press Ctrl-C.
"""

import argparse
import os
import pathlib
import subprocess
import sys
import threading

import drivesimulator

PROJECT = pathlib.Path(__file__).resolve().parents[1]
BOARD = "esp32s3_devkitc/esp32s3/procpu/qemu"
TIME_LIMIT = 90  # s, without the build

# QEMU counts the CPU's cycles at 40 MHz. With the real 240 MHz, time would run 6 times
# too slowly in the firmware, and the simulator's replies would seem to come early.
CLOCK = "-DCONFIG_SYS_CLOCK_HW_CYCLES_PER_SEC=40000000"


def build(source, directory, *options):
    command = ["west", "build", "-p", "auto", "-b", BOARD, "-d", directory, source, "--", CLOCK, *options]
    result = subprocess.run(command, cwd=PROJECT, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if result.returncode != 0:
        sys.exit(result.stdout + "\nThe build failed.")


def start_qemu(directory, port):
    qemu = pathlib.Path(os.environ.get("ESPRESSIF_QEMU_PATH", "")) / "qemu-system-xtensa"
    return subprocess.Popen(
        [qemu, "-nographic", "-machine", "esp32s3", "-no-reboot",
         "-drive", f"file={directory / 'zephyr/flash_image.bin'},if=mtd,format=raw",
         "-serial", "mon:stdio",  # UART0: the console
         # UART1: Modbus. Without nodelay, TCP holds most of each message back for 40 ms.
         "-serial", f"tcp:127.0.0.1:{port},nodelay=on"],
        stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--firmware", action="store_true", help="run the firmware instead of the tests")
    arguments = parser.parse_args()

    if arguments.firmware:
        directory = PROJECT / "build/qemu"
        build(PROJECT, directory, f"-DEXTRA_DTC_OVERLAY_FILE={PROJECT / 'boards/esp32s3_devkitc_procpu.overlay'}")
    else:
        directory = PROJECT / "build/qemutest"
        build(PROJECT / "tests/qemu", directory)

    def log(text):
        if arguments.firmware:
            print(f"    drive: {text}", flush=True)

    listener = drivesimulator.listen(0)
    threading.Thread(target=drivesimulator.serve_tcp, args=(listener, drivesimulator.Drive(), log), daemon=True).start()

    qemu = start_qemu(directory, listener.getsockname()[1])
    timer = threading.Timer(TIME_LIMIT, qemu.kill)
    if not arguments.firmware:
        timer.start()
    result = "no result: it crashed, or took too long"
    try:
        for line in qemu.stdout:
            print(line, end="", flush=True)
            if "PROJECT EXECUTION" in line:
                result = line.strip()
                break
    except KeyboardInterrupt:
        pass
    finally:
        timer.cancel()
        qemu.kill()
        qemu.wait()
    if not arguments.firmware and result != "PROJECT EXECUTION SUCCESSFUL":
        sys.exit(f"The tests failed: {result}")


if __name__ == "__main__":
    main()
