#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Puts the web page together in one file: buildpage.py OUTPUT. The build runs this."""

import json
import pathlib
import re
import sys

FOLDER = pathlib.Path(__file__).resolve().parents[1] / "web"


def build():
    def insert(match):
        name = match[1]
        text = (FOLDER / name).read_text()
        if name.endswith(".json"):
            text = json.dumps(json.loads(text), separators=(",", ":")) + ";//"
        if "</script" in text or "</style" in text:
            raise ValueError(f"{name} would end its element in the page")
        return text

    return re.sub(r"/\*\{([\w.]+)\}\*/", insert, (FOLDER / "index.html").read_text())


if __name__ == "__main__":
    pathlib.Path(sys.argv[1]).write_text(build())
