# SPDX-License-Identifier: MIT
"""Tests of what scripts/buildweb.sh asks west for, with a stand-in for west.

    pytest tests/buildweb
"""

import os
import pathlib
import shutil
import subprocess

import pytest

SCRIPT = pathlib.Path(__file__).resolve().parents[2] / "scripts/buildweb.sh"

# Notes its arguments, and makes the file that the script expects from a build.
WEST = """#!/bin/sh
printf '%s\\n' "$@" > "$WEST_ARGUMENTS"
while [ "$1" != -d ]; do shift; done
mkdir -p "$2/panel/zephyr"
echo firmware > "$2/panel/zephyr/zephyr.signed.bin"
"""


@pytest.fixture
def build(tmp_path):
    project = tmp_path / "panel"
    tools = tmp_path / "tools"
    (project / "scripts").mkdir(parents=True)
    tools.mkdir()
    shutil.copy(SCRIPT, project / "scripts")
    # A key would have to be made with imgtool, which mustn't be needed.
    for name, text in (("west", WEST), ("imgtool", "#!/bin/sh\nexit 1\n")):
        (tools / name).write_text(text)
        (tools / name).chmod(0o755)
    arguments = tmp_path / "arguments"

    def run(board):
        environment = {**os.environ, "PATH": f"{tools}:{os.environ['PATH']}", "WEST_ARGUMENTS": str(arguments)}
        result = subprocess.run([project / "scripts/buildweb.sh", board], env=environment, capture_output=True, text=True, check=False)
        return project, result, arguments.read_text().splitlines() if arguments.exists() else []

    return run


def test_the_firmware_is_not_signed(build):
    project, result, arguments = build("esp32s3_rs485_can/esp32s3/procpu")
    assert result.returncode == 0, result.stderr
    assert "-DSB_CONFIG_BOOTLOADER_MCUBOOT=y" in arguments
    assert "-DSB_CONFIG_BOOT_SIGNATURE_TYPE_NONE=y" in arguments
    assert not [a for a in arguments if "KEY" in a]
    assert not (project / "keys").exists()


def test_the_file_is_named_after_the_board(build):
    project, result, _ = build("esp32s3_rs485_can/esp32s3/procpu")
    file = "build/web_esp32s3_rs485_can/spindle-panel-esp32s3_rs485_can.bin"
    assert (project / file).read_text() == "firmware\n"
    assert f"0x20000 {file}" in result.stdout
    assert f"install {file} on the web page" in result.stdout


def test_a_board_without_a_web_version_is_refused(build):
    _, result, arguments = build("rpi_pico")
    assert result.returncode == 1
    assert "There is no web version for rpi_pico" in result.stderr
    assert not arguments
