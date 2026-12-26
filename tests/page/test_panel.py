# SPDX-License-Identifier: MIT
"""Runs panel.test.js with Node.js, if there is one. VS Code brings its own."""

import pathlib
import shutil
import subprocess

import pytest

FOLDER = pathlib.Path(__file__).resolve().parent


def find_node():
    others = pathlib.Path.home().glob(".vscode-server*/bin/*/node")
    return shutil.which("node") or next((str(path) for path in others), None)


def test_panel_js():
    node = find_node()
    if node is None:
        pytest.skip("Node.js isn't installed")
    result = subprocess.run([node, "--test", "--test-reporter=tap", str(FOLDER / "panel.test.js")], capture_output=True, text=True)
    assert result.returncode == 0, result.stdout + result.stderr
