#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""A simple XP200 servo drive with a motor, for testing without the real ones.

It speaks Modbus RTU, as chapter 9 of the drive's manual describes, over TCP (for
QEMU, whose serial ports can connect to it) or a pseudo-terminal (for native_sim).
Only the bytes and their timing are simulated. A wrong baud rate or parity, or a fault in
the RS-485 direction, goes unnoticed.

Writing to the addresses from 0xF000, which the real drive doesn't have, makes things go
wrong on purpose. See the constants below.
"""

import argparse
import os
import socket
import time
import tty

UNIT = 1
PARAMETER_COUNT = 300
STATUS_COUNT = 0x28
STATUS_AS_PARAMETERS = 0x1000  # FC03 finds the status here
MAX_SILENCE = 0.05  # after this many seconds, the rest of a broken message is dropped

# Test commands: write these with FC06.
SET_ALARM = 0xF000
IGNORE_NEXT = 0xF001  # as if the next N messages never arrived
REFUSE_NEXT = 0xF002  # reply to the next N with an exception
CORRUPT_NEXT = 0xF003  # carry out the next N, but reply with a bad CRC
DELAY_NEXT_MS = 0xF004  # carry out the next message, and reply this much later
RESPONSE_MS = 0xF005  # reply this much later from now on
RESTART = 0xF006  # as if someone switched the drive off and on

ILLEGAL_FUNCTION, ILLEGAL_ADDRESS, ILLEGAL_VALUE, DEVICE_FAILURE = 1, 2, 3, 4

CHARACTER_TIME = 11 / 19200  # s: 8 data bits, a start, parity and stop bit
MESSAGE_GAP = 3.5  # characters

COAST_MS = 2000  # per 1000 r/min, when nothing brakes the motor


def add_crc(message):
    crc = 0xFFFF
    for byte in message:
        crc ^= byte
        for _ in range(8):
            crc = (crc >> 1) ^ 0xA001 if crc & 1 else crc >> 1
    return message + crc.to_bytes(2, "little")


def signed(value):
    return value - 0x10000 if value & 0x8000 else value


class Drive:
    """The parameters and the motor. The speed follows from the time that has passed."""

    def __init__(self, clock=time.monotonic):
        self._clock = clock
        self._time = clock()
        self._speed = 0.0
        self._alarm = 0
        self.parameters = dict.fromkeys(range(PARAMETER_COUNT), 0)
        # As README.md tells the user to set them.
        self.parameters.update({4: 1, 25: 1, 60: 100, 61: 100, 75: 3500, 100: -15 & 0xFFFF, 160: 10, 181: UNIT, 182: 2, 183: 1})
        self._stored = dict(self.parameters)

    @property
    def speed(self):
        self._turn()
        return round(self._speed)

    @speed.setter
    def speed(self, value):
        self._turn()
        self._speed = float(value)

    @property
    def alarm(self):
        return self._alarm

    @alarm.setter
    def alarm(self, value):
        self._turn()
        self._alarm = value

    def set_parameter(self, address, value):
        self._turn()
        self.parameters[address] = value

    def store(self):
        self._stored = dict(self.parameters)

    def restart(self):
        self._turn()
        self.parameters = dict(self._stored)
        self._speed = 0.0
        self._alarm = 0

    def _turn(self):
        now = self._clock()
        elapsed_ms, self._time = (now - self._time) * 1000, now
        parameters = self.parameters
        target = 0
        if parameters[98] != 1 or self._alarm != 0:
            ms_per_1000 = COAST_MS
        else:
            if parameters[121] != 100:  # 00100: the zero speed clamp
                limit = parameters[75]
                target = max(-limit, min(limit, signed(parameters[137])))
            is_speeding_up = abs(target) > abs(self._speed)
            ms_per_1000 = max(1, parameters[60 if is_speeding_up else 61])
        change = elapsed_ms * 1000 / ms_per_1000
        self._speed = max(self._speed - change, min(self._speed + change, target))


class ModbusError(Exception):
    pass


class Server:
    """Finds the messages in the bytes that arrive, and answers them."""

    def __init__(self, drive, log=lambda text: None):
        self.drive = drive
        self._log = log
        self._buffer = b""
        self._last_time = 0.0
        self._pending = dict.fromkeys((IGNORE_NEXT, REFUSE_NEXT, CORRUPT_NEXT, DELAY_NEXT_MS, RESPONSE_MS), 0)

    def receive(self, data):
        """Returns a list of (delay in seconds, reply)."""
        now = self.drive._clock()
        if now - self._last_time > MAX_SILENCE:
            self._buffer = b""
        self._last_time = now
        self._buffer += data

        replies = []
        while (length := self._get_length()) is not None and len(self._buffer) >= length:
            message, self._buffer = self._buffer[:length], self._buffer[length:]
            if add_crc(message[:-2]) != message:
                self._log(f"bad CRC: {message.hex(' ')}")
                self._buffer = b""  # no telling where the next one starts
            elif message[0] == UNIT:
                replies += self._answer(message[1], message[2:-2])
        return replies

    def _get_length(self):
        """The length of the message at the start of the buffer. None: not known yet."""
        if len(self._buffer) < 2:
            return None
        function = self._buffer[1]
        if function == 0x10:
            return 9 + self._buffer[6] if len(self._buffer) > 6 else None
        return {0x41: 4, 0x42: 5, 0x43: 4}.get(function, 8)

    def _answer(self, function, data):
        address, value = int.from_bytes(data[:2], "big"), int.from_bytes(data[2:4], "big")
        if function == 0x06 and address >= SET_ALARM:
            self._log(f"test command 0x{address:04X}: {value}")
            if address == SET_ALARM:
                self.drive.alarm = value
            elif address == RESTART:
                self.drive.restart()
            else:
                self._pending[address] = value
            return [(0, add_crc(bytes([UNIT, function]) + data))]

        if self._take(IGNORE_NEXT):
            return []
        try:
            if self._take(REFUSE_NEXT):
                raise ModbusError(DEVICE_FAILURE)
            reply = bytes([UNIT, function]) + self._execute(function, data)
        except ModbusError as error:
            reply = bytes([UNIT, function | 0x80, error.args[0]])
            self._log(f"refused 0x{function:02X} {data.hex(' ')}: exception {error.args[0]}")
        reply = add_crc(reply)
        if self._take(CORRUPT_NEXT):
            reply = reply[:-1] + bytes([reply[-1] ^ 0xFF])
        delay_ms, self._pending[DELAY_NEXT_MS] = self._pending[DELAY_NEXT_MS], 0
        return [((delay_ms + self._pending[RESPONSE_MS]) / 1000, reply)]

    def _take(self, command):
        if self._pending[command] == 0:
            return False
        self._pending[command] -= 1
        return True

    def _execute(self, function, data):
        """Returns the data of the reply."""
        address, value = int.from_bytes(data[:2], "big"), int.from_bytes(data[2:4], "big")
        if function in (0x03, 0x04):
            return self._read(function, address, value)
        if function == 0x06:
            self._write(address, value)
            return data
        if function == 0x10:
            values = data[5:]
            if not 1 <= value <= 10 or len(values) != 2 * value:
                raise ModbusError(ILLEGAL_VALUE)
            if address + value > PARAMETER_COUNT:
                raise ModbusError(ILLEGAL_ADDRESS)
            for i in range(value):
                self._write(address + i, int.from_bytes(values[2 * i:2 * i + 2], "big"))
            return data[:4]
        if function == 0x43:
            self.drive.alarm = 0
            self._log("alarm cleared")
            return b""
        if function == 0x41:
            self.drive.store()
            self._log("parameters stored")
            return b""
        if function == 0x08:  # echo
            return data
        raise ModbusError(ILLEGAL_FUNCTION)

    def _read(self, function, address, count):
        if not 1 <= count <= 8:
            raise ModbusError(ILLEGAL_VALUE)
        is_status = function == 0x04 or address >= STATUS_AS_PARAMETERS
        if is_status and function == 0x03:
            address -= STATUS_AS_PARAMETERS
        if address + count > (STATUS_COUNT if is_status else PARAMETER_COUNT):
            raise ModbusError(ILLEGAL_ADDRESS)
        if is_status:
            speed = self.drive.speed
            status = {0x00: speed, 0x1A: self.drive.alarm, 0x1B: speed * 10}
            values = [status.get(address + i, 0) for i in range(count)]
        else:
            values = [self.drive.parameters[address + i] for i in range(count)]
        return bytes([2 * count]) + b"".join((value & 0xFFFF).to_bytes(2, "big") for value in values)

    def _write(self, address, value):
        if address >= PARAMETER_COUNT:
            raise ModbusError(ILLEGAL_ADDRESS)
        if self.drive.parameters[address] != value:
            self._log(f"Pr{address:03} = {signed(value)}   (motor at {self.drive.speed} r/min)")
        self.drive.set_parameter(address, value)


def listen(port):
    """Only this computer can connect. Port 0 picks a free one."""
    return socket.create_server(("127.0.0.1", port))


def serve_tcp(listener, drive, log=lambda text: None):
    while True:
        connection, _ = listener.accept()
        log("connected")
        with connection:
            connection.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
            try:
                serve(lambda: connection.recv(256), connection.sendall, Server(drive, log))
            except ConnectionError:
                pass
        log("disconnected")


def serve(read, write, server, sleep=time.sleep):
    while data := read():
        for delay, reply in server.receive(data):
            # A reply can't be complete sooner than this. Zephyr relies on it: it throws
            # away whatever arrives before it has finished sending.
            sleep(delay + (len(data) + MESSAGE_GAP + len(reply)) * CHARACTER_TIME)
            write(reply)


def main():
    parser = argparse.ArgumentParser(description="Simulates the XP200 servo drive.")
    parser.add_argument("--tcp", type=int, default=5020, metavar="PORT", help="wait for QEMU on this TCP port (default: 5020)")
    parser.add_argument("--serial", metavar="DEVICE", help="use this pseudo-terminal instead, such as /dev/pts/1 for native_sim")
    arguments = parser.parse_args()

    start = time.monotonic()

    def log(text):
        print(f"[{time.monotonic() - start:8.3f}] {text}", flush=True)

    try:
        if arguments.serial:
            device = os.open(arguments.serial, os.O_RDWR | os.O_NOCTTY)
            tty.setraw(device)  # also makes reading wait for data, which Zephyr turns off
            serve(lambda: os.read(device, 256), lambda reply: os.write(device, reply), Server(Drive(), log))
        else:
            listener = listen(arguments.tcp)
            log(f"waiting on port {arguments.tcp}")
            serve_tcp(listener, Drive(), log)
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
