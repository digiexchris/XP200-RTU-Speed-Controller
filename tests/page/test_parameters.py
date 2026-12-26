# SPDX-License-Identifier: MIT
"""Checks web/parameters.json against the rules in the firmware. Run with: pytest tests/page"""

import json
import pathlib
import subprocess

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[2]
PARAMETERS = json.loads((ROOT / "web/parameters.json").read_text())
READ_ONLY = {1, 3}

PROGRAM = """
#include "control/settings.hpp"
#include <cstdio>
int main()
{
    for (int i = 0; i < 208; ++i)
    {
        const auto number = static_cast<std::uint16_t>(i);
        if (!Spindle::IsWritable(number)) { continue; }
        std::printf("%d %d", i, (Spindle::IsControlled(number) ? 1 : 0) + (Spindle::NeedsRestart(number) ? 2 : 0));
        for (int value = -32768; value < 32768; ++value)
        {
            if (!Spindle::IsSafe(number, static_cast<std::int16_t>(value))) { std::printf(" %d", value); }
        }
        std::printf("\\n");
    }
}
"""


@pytest.fixture(scope="module")
def rules(tmp_path_factory):
    """For each writable parameter: whether the panel controls it, the values it refuses, and
    whether it needs a restart."""
    folder = tmp_path_factory.mktemp("rules")
    (folder / "main.cpp").write_text(PROGRAM)
    subprocess.run(["g++", "-std=c++17", f"-I{ROOT / 'src'}", folder / "main.cpp", ROOT / "src/control/settings.cpp",
                    "-o", folder / "rules"], check=True)
    lines = subprocess.run([folder / "rules"], check=True, capture_output=True, text=True).stdout.splitlines()
    numbers = [[int(word) for word in line.split()] for line in lines]
    return {line[0]: (bool(line[1] & 1), set(line[2:]), bool(line[1] & 2)) for line in numbers}


def test_has_every_parameter_once_in_order(rules):
    assert [p["id"] for p in PARAMETERS] == sorted(set(rules) | READ_ONLY)


def test_read_only_and_controlled(rules):
    assert {p["id"] for p in PARAMETERS if p.get("fixed")} == READ_ONLY
    assert {p["id"] for p in PARAMETERS if p.get("controlled")} == {i for i, rule in rules.items() if rule[0]}


def test_required_values_are_the_firmware_s(rules):
    everything = set(range(-32768, 32768))
    required = {p["id"]: p["required"] for p in PARAMETERS if "required" in p}
    expected = {i: (everything - rule[1]).pop() for i, rule in rules.items() if len(everything - rule[1]) == 1}
    assert required == expected


def test_restart_is_the_firmware_s(rules):
    assert {p["id"] for p in PARAMETERS if p.get("restart")} == {i for i, rule in rules.items() if rule[2]}


def test_each_is_described():
    for p in PARAMETERS:
        assert p["name"] and p["text"].endswith("."), p["id"]
        assert set(p["modes"]) <= set("PST") and p["modes"], p["id"]
        text = json.dumps(p, ensure_ascii=False)
        assert text.isascii(), p["id"]


def test_names_are_unique():
    names = [p["name"] for p in PARAMETERS]
    assert len(names) == len(set(names))


def test_ranges():
    for p in PARAMETERS:
        if p["min"] is None:
            assert p["id"] in {1, 2, 3} and p["max"] is None and p["default"] is None
            continue
        assert -32768 <= p["min"] <= p["default"] <= p["max"] <= 32767, p["id"]
        assert p["min"] <= p.get("required", p["default"]) <= p["max"], p["id"]
        for value in p.get("values", {}):
            assert p["min"] <= int(value) <= p["max"], p["id"]
