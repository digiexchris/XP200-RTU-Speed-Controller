# SPDX-License-Identifier: MIT
"""Runs the whole firmware on this computer, against the simulated drive, and uses its
console as someone would. Takes about a minute, as it runs in real time.

    pytest tests/firmware
"""

import os
import pathlib
import re
import subprocess
import sys
import threading
import time
import tty

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))

import drivesimulator  # noqa: E402


@pytest.fixture(scope="session")
def program():
    """With the emulated e-stop released, and the switch at Off."""
    folder = ROOT / "build/firmwaretest"
    subprocess.run(["west", "build", "-p", "auto", "-b", "native_sim", "-d", folder, ROOT, "--",
                    f"-DEXTRA_DTC_OVERLAY_FILE={ROOT / 'web/native_sim.overlay'}"], check=True, stdout=subprocess.DEVNULL)
    return folder / "zephyr/zephyr.exe"


class Bench:
    def __init__(self, program, flash):
        self.program = program
        self.flash = flash
        self.drive = drivesimulator.Drive()
        self.process = None

    def start(self):
        self.process = subprocess.Popen([self.program, f"-flash={self.flash}"], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        ports = {}
        while len(ports) < 2:
            line = self.process.stdout.readline()
            assert line, "the firmware ended"
            if match := re.match(r"(\S+) connected to pseudotty: (\S+)", line):
                ports[match[1]] = match[2]
        threading.Thread(target=self.process.stdout.read, daemon=True).start()
        modbus = os.open(ports.pop("uart2"), os.O_RDWR | os.O_NOCTTY)
        self.console = os.open(ports.popitem()[1], os.O_RDWR | os.O_NOCTTY)
        self.text = ""
        for port in (modbus, self.console):
            tty.setraw(port)
        server = drivesimulator.Server(self.drive)
        threading.Thread(target=self._serve, args=(modbus, server), daemon=True).start()
        threading.Thread(target=self._listen, args=(self.console,), daemon=True).start()

    @staticmethod
    def _serve(port, server):
        try:
            drivesimulator.serve(lambda: os.read(port, 256), lambda reply: os.write(port, reply), server)
        except OSError:
            pass  # the firmware has gone

    def _listen(self, port):
        try:
            while data := os.read(port, 256):
                self.text += data.decode(errors="replace")
        except OSError:
            pass

    def kill(self):
        if self.process:
            self.process.kill()
            self.process.wait()

    def type(self, command, answer, tries=5):
        """Types a command until the answer is what it should be."""
        for _ in range(tries):
            self.text = ""
            os.write(self.console, (command + "\r").encode())
            if self.wait(lambda: answer in self.text, 2):
                return
        raise AssertionError(f"{command}: {self.text}")

    @staticmethod
    def wait(is_done, seconds):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            if is_done():
                return True
            time.sleep(0.05)
        return is_done()


@pytest.fixture
def bench(program, tmp_path):
    bench = Bench(program, tmp_path / "flash.bin")
    # As left by a panel that lost its power.
    bench.drive.set_parameter(137, 500)
    bench.drive.set_parameter(98, 1)
    bench.start()
    yield bench
    bench.kill()


def test_motor_from_the_console(bench):
    drive = bench.drive
    assert bench.wait(lambda: drive.parameters[98] == 0 and drive.parameters[137] == 0, 3), "stops what was running"
    bench.type("drive run 10", "Only in manual mode")
    bench.type("drive manual on", "Manual mode is on")
    bench.type("drive run 10", "Running")
    assert bench.wait(lambda: drive.speed == 350, 3), drive.speed
    bench.type("drive stop", "Stopping")
    assert bench.wait(lambda: drive.speed == 0 and drive.parameters[98] == 0, 3)

    # Whoever started it has gone, or the cable has.
    bench.type("drive run -10", "Running")
    time.sleep(20)
    assert drive.speed == -350
    os.write(bench.console, b"x")  # someone starts to type
    time.sleep(20)
    assert drive.speed == -350
    assert bench.wait(lambda: drive.speed == 0 and drive.parameters[98] == 0, 15)
    bench.type("\bdrive run 10", "Only in manual mode")


def test_power_failure_while_saving(bench):
    drive = bench.drive
    bench.type("drive status", "Alarm code: 0")
    bench.type("drive set 61 200", "Saving")
    bench.kill()
    drive.restart()  # it wasn't stored yet
    drive.parameters[61] = 100
    drive.store()
    bench.start()
    assert bench.wait(lambda: drive._stored[61] == 200, 10)
    bench.type("drive changes", "No changes are waiting", tries=8)


def test_drive_restart_is_noticed(bench):
    drive = bench.drive
    bench.type("drive status", "Alarm code: 0")
    bench.type("drive set 38 7", "Saving")
    assert bench.wait(lambda: drive._stored[38] == 7, 10)
    bench.type("drive manual on", "Not possible now", tries=8)
    time.sleep(6)
    drive.restart()
    bench.type("drive manual on", "Manual mode is on")
    assert drive._stored[153] == drive.parameters[153]
