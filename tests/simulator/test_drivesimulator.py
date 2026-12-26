# SPDX-License-Identifier: MIT
"""Tests of scripts/drivesimulator.py. Run them with: pytest tests/simulator"""

import os
import pathlib
import select
import socket
import subprocess
import sys
import termios
import threading
import time

import pytest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2] / "scripts"))

import drivesimulator  # noqa: E402
from drivesimulator import Drive, Server  # noqa: E402


class Bench:
    def __init__(self):
        self.now = 0.0
        self.drive = Drive(clock=lambda: self.now)
        self.server = Server(self.drive)

    def wait(self, seconds):
        self.now += seconds

    def send(self, text):
        """Sends a message without its CRC, and returns the replies without theirs."""
        replies = []
        for _, reply in self.server.receive(drivesimulator.add_crc(bytes.fromhex(text))):
            assert drivesimulator.add_crc(reply[:-2]) == reply
            replies.append(reply[:-2].hex(" "))
        return replies

    def write(self, address, value):
        text = f"01 06 {address:04x} {value & 0xffff:04x}"
        assert self.send(text) == [bytes.fromhex(text).hex(" ")]


@pytest.fixture
def bench():
    return Bench()


def test_crc_of_a_known_message():
    # From the firmware's first message on native_sim.
    assert drivesimulator.add_crc(bytes.fromhex("010600620000")).hex() == "0106006200002814"


def test_write_is_echoed_and_can_be_read_back(bench):
    bench.write(137, -1500)
    assert bench.send("01 03 0089 0001") == ["01 03 02 fa 24"]


def test_write_several_parameters(bench):
    assert bench.send("01 10 003c 0002 04 0064 00c8") == ["01 10 00 3c 00 02"]
    assert bench.send("01 03 003c 0002") == ["01 03 04 00 64 00 c8"]


def test_read_status(bench):
    bench.drive.speed = -100
    bench.drive.alarm = 12
    assert bench.send("01 04 0000 0001") == ["01 04 02 ff 9c"]
    assert bench.send("01 04 001a 0002") == ["01 04 04 00 0c fc 18"]
    assert bench.send("01 03 1000 0001") == ["01 03 02 ff 9c"], "status is at 0x1000 with FC03"


def test_echo_diagnostic(bench):
    assert bench.send("01 08 1234 0000") == ["01 08 12 34 00 00"]


def test_errors(bench):
    assert bench.send("01 04 0028 0001") == ["01 84 02"], "past the last status value"
    assert bench.send("01 04 0000 0009") == ["01 84 03"], "at most 8 values"
    assert bench.send("01 04 0000 0000") == ["01 84 03"]
    assert bench.send("01 06 0320 0000") == ["01 86 02"], "no such parameter"
    assert bench.send("01 05 0000 0000") == ["01 85 01"], "no such function"


def test_other_units_and_bad_crcs_get_no_reply(bench):
    assert bench.send("02 06 0062 0001") == []
    assert bench.server.receive(bytes.fromhex("0106006200002815")) == []
    assert bench.send("01 04 0000 0001") == ["01 04 02 00 00"], "the next message works"


def test_message_in_pieces_and_two_at_once(bench):
    message = drivesimulator.add_crc(bytes.fromhex("010400000001"))
    assert bench.server.receive(message[:3]) == []
    assert len(bench.server.receive(message[3:])) == 1
    assert len(bench.server.receive(message + message)) == 2


def test_rest_of_a_broken_message_is_dropped_after_a_silence(bench):
    assert bench.server.receive(b"\x01\x06\x00") == []
    bench.wait(0.1)
    assert bench.send("01 04 0000 0001") == ["01 04 02 00 00"]


def test_motor_ramps_up_and_brakes(bench):
    bench.write(137, 1000)
    bench.write(98, 1)
    bench.wait(0.05)
    assert bench.drive.speed == 500, "Pr060: 100 ms per 1000 r/min"
    bench.wait(1)
    assert bench.drive.speed == 1000
    bench.write(137, 0)
    bench.wait(0.05)
    assert bench.drive.speed == 500, "Pr061"
    bench.wait(1)
    assert bench.drive.speed == 0


def test_motor_reverses_and_obeys_the_speed_limit(bench):
    bench.write(98, 1)
    bench.write(137, -5000)
    bench.wait(10)
    assert bench.drive.speed == -3500, "Pr075"


def test_motor_coasts_when_disabled(bench):
    bench.write(137, 1000)
    bench.write(98, 1)
    bench.wait(1)
    bench.write(98, 0)
    bench.wait(0.1)
    assert 900 < bench.drive.speed < 1000, "slower than braking"
    bench.wait(60)
    assert bench.drive.speed == 0


def test_position_hold_stops_the_motor(bench):
    bench.write(137, 1000)
    bench.write(98, 1)
    bench.wait(1)
    bench.write(121, 100)
    bench.wait(1)
    assert bench.drive.speed == 0


def test_alarm_stops_the_motor_until_cleared(bench):
    bench.write(137, 1000)
    bench.write(98, 1)
    bench.wait(1)
    bench.drive.alarm = 9
    bench.wait(60)
    assert bench.drive.speed == 0
    assert bench.send("01 43") == ["01 43"]
    assert bench.drive.alarm == 0
    bench.wait(1)
    assert bench.drive.speed == 1000, "still enabled, like the real drive may be"


def test_test_commands(bench):
    bench.write(drivesimulator.SET_ALARM, 7)
    assert bench.drive.alarm == 7

    bench.write(drivesimulator.IGNORE_NEXT, 2)
    assert bench.send("01 04 0000 0001") == []
    assert bench.send("01 04 0000 0001") == []
    assert bench.send("01 04 0000 0001") == ["01 04 02 00 00"]

    bench.write(drivesimulator.REFUSE_NEXT, 1)
    assert bench.send("01 06 0062 0001") == ["01 86 04"]
    assert bench.drive.parameters[98] == 0, "a refused write isn't carried out"
    bench.write(98, 1)

    bench.write(drivesimulator.CORRUPT_NEXT, 1)
    message = drivesimulator.add_crc(bytes.fromhex("010400000001"))
    [(_, reply)] = bench.server.receive(message)
    assert drivesimulator.add_crc(reply[:-2]) != reply

    bench.write(drivesimulator.DELAY_NEXT_MS, 150)
    assert [delay for delay, _ in bench.server.receive(message)] == [0.15]
    assert [delay for delay, _ in bench.server.receive(message)] == [0]


def test_response_time_stays_until_changed(bench):
    message = drivesimulator.add_crc(bytes.fromhex("010400000001"))
    bench.write(drivesimulator.RESPONSE_MS, 40)
    assert [delay for delay, _ in bench.server.receive(message)] == [0.04]
    assert [delay for delay, _ in bench.server.receive(message)] == [0.04]
    bench.write(drivesimulator.RESPONSE_MS, 0)
    assert [delay for delay, _ in bench.server.receive(message)] == [0]


def test_ignored_write_is_not_carried_out_but_a_lost_reply_is(bench):
    bench.write(drivesimulator.IGNORE_NEXT, 1)
    assert bench.send("01 06 0062 0001") == []
    assert bench.drive.parameters[98] == 0

    bench.write(drivesimulator.CORRUPT_NEXT, 1)
    bench.server.receive(drivesimulator.add_crc(bytes.fromhex("010600620001")))
    assert bench.drive.parameters[98] == 1


def test_reply_takes_as_long_as_on_a_real_line():
    # 8 bytes each way and a gap of 3.5, of 11 bits each at 19200 baud.
    sleeps, replies = [], []
    message = drivesimulator.add_crc(bytes.fromhex("010600620000"))
    incoming = [message, b""]
    drivesimulator.serve(lambda: incoming.pop(0), replies.append, Server(Drive()), sleep=sleeps.append)
    assert replies == [message]
    assert sleeps == [pytest.approx(0.0112, abs=0.0001)]


def test_over_tcp():
    listener = drivesimulator.listen(0)
    threading.Thread(target=drivesimulator.serve_tcp, args=(listener, Drive()), daemon=True).start()
    message = drivesimulator.add_crc(bytes.fromhex("010400000001"))
    for _ in range(2):  # a second connection works too, after QEMU restarts
        with socket.create_connection(listener.getsockname(), timeout=2) as connection:
            connection.sendall(message)
            assert connection.recv(100) == drivesimulator.add_crc(bytes.fromhex("0104020000"))


def test_a_quiet_pseudo_terminal_is_not_the_end():
    """Zephyr sets its pseudo-terminal so that reading returns nothing if there is no data."""
    controller, device = os.openpty()
    settings = termios.tcgetattr(device)
    settings[6][termios.VMIN] = 0
    settings[6][termios.VTIME] = 0
    settings[3] &= ~termios.ICANON
    termios.tcsetattr(device, termios.TCSANOW, settings)
    simulator = subprocess.Popen([sys.executable, drivesimulator.__file__, "--serial", os.ttyname(device)])
    try:
        time.sleep(0.5)
        # Has the bytes that a terminal would treat as commands: 0x04 ends a text.
        os.write(controller, drivesimulator.add_crc(bytes.fromhex("010400000001")))
        expected = drivesimulator.add_crc(bytes.fromhex("0104020000"))
        reply = b""
        while len(reply) < len(expected) and select.select([controller], [], [], 2)[0]:
            reply += os.read(controller, 100)
        assert simulator.poll() is None
        assert reply == expected
    finally:
        simulator.terminate()
        simulator.wait()
        os.close(controller)
        os.close(device)


def test_only_stored_parameters_survive_a_restart(bench):
    bench.write(153, 7)
    bench.write(75, 3000)
    assert bench.send("01 41") == ["01 41"]
    bench.write(153, 8)
    bench.write(98, 1)
    bench.drive.alarm = 4
    bench.write(drivesimulator.RESTART, 1)
    assert (bench.drive.parameters[153], bench.drive.parameters[75]) == (7, 3000)
    assert (bench.drive.parameters[98], bench.drive.alarm, bench.drive.speed) == (0, 0, 0)
