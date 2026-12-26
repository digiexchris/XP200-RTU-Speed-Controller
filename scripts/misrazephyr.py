#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Checks all of our code against MISRA C++:2023 with CodeQL, including what needs Zephyr.

It uses the compile settings of a few native_sim builds, of which it only generates the
headers. scripts/misra.sh is quicker, but leaves out the code that needs Zephyr. CodeQL's
licence covers open-source projects only.

Zephyr's macros become part of our code, so CodeQL reports them there. misrazephyr.toml
lists those and our other exceptions, each with its reason. This fails if there is a finding
that isn't in the list, or something in the list that isn't needed any more.
"""

import concurrent.futures
import json
import pathlib
import re
import shlex
import subprocess
import sys
import tomllib
from typing import NamedTuple

ROOT = pathlib.Path(__file__).resolve().parents[1]
OUT = ROOT / "build/misra/zephyr"
RULES = "/opt/codeql-misra"

# The web version has nearly everything. The simulator has no encoder, Wi-Fi or bootloader, so
# for the code that uses those, the settings come from their tests.
BUILDS = {
    "app": (".", ["-DEXTRA_CONF_FILE=web/web.conf;web/native_sim.conf", "-DEXTRA_DTC_OVERLAY_FILE=web/native_sim.overlay"]),
    "panel": ("tests/panel", []),
    "encoder": ("tests/encoder", []),
    "network": ("tests/network", []),
    "upgrade": ("tests/upgrade", []),
}

# Code that is generated or compiled for the program itself gets in the way of the check.
# Without exceptions, CodeQL doesn't see "noexcept".
UNWANTED = ("-fsanitize", "-fstack-usage", "-fno-exceptions")


class Finding(NamedTuple):
    file: str
    line: int
    rule: str
    message: str
    source: str


class Problem(NamedTuple):
    """An exception that isn't needed."""
    rule: str
    line: str


def get_command(entry):
    """From an entry of compile_commands.json, the command that only checks the syntax."""
    words = [word for word in shlex.split(entry["command"]) if not word.startswith(UNWANTED)]
    output = words.index("-o")
    return words[:output] + words[output + 2:] + ["-fsyntax-only"]


def read_findings(sarif, root):
    """The findings in src/, sorted, and each only once."""
    run = sarif["runs"][0]
    numbers = {}
    for tool in [run["tool"]["driver"], *run["tool"].get("extensions", [])]:
        for rule in tool.get("rules", []):
            for tag in rule["properties"].get("tags", []):
                if match := re.search(r"/id/(?:rule|dir)-([\d-]+)$", tag):
                    numbers[rule["id"]] = match[1].replace("-", ".")
    findings = set()
    for result in run["results"]:
        place = result["locations"][0]["physicalLocation"]
        file = place["artifactLocation"]["uri"]
        if file.startswith("src/"):
            line = place.get("region", {}).get("startLine", 1)
            source = (root / file).read_text().split("\n")[line - 1].strip()
            message = " ".join(result["message"]["text"].split())
            findings.add(Finding(file, line, numbers.get(result["ruleId"], result["ruleId"]), message, source))
    return sorted(findings)


def read_exceptions(path):
    return tomllib.loads(path.read_text())["exception"]


def sort_out(findings, exceptions):
    """Returns the findings that aren't excepted, and the rules of exceptions that excepted nothing."""
    used = set()
    left = []
    for finding in findings:
        fitting = [(index, finding.rule) for index, exception in enumerate(exceptions)
                   if finding.rule in exception["rules"] and exception.get("file", finding.file) == finding.file
                   and re.search(exception["line"], finding.source)]
        used.update(fitting)
        if not fitting:
            left.append(finding)
    unused = [Problem(rule, exception["line"]) for index, exception in enumerate(exceptions)
              for rule in exception["rules"] if (index, rule) not in used]
    return left, unused


def run(command, log):
    """Ends the program if the command fails."""
    with open(log, "w") as output:
        code = subprocess.run(command, cwd=ROOT, stdout=output, stderr=subprocess.STDOUT).returncode
    if code != 0:
        print("\n".join(log.read_text().split("\n")[-20:]))
        sys.exit(2)


def generate_headers(name):
    source, options = BUILDS[name]
    folder = OUT / name
    log = OUT / f"{name}.log"
    run(["west", "build", "-p", "auto", "--cmake-only", "-b", "native_sim", "-d", folder, source, "--", *options], log)
    run(["ninja", "-C", folder, "cmake_object_order_depends_target_app"], log)


def compile_all():
    """CodeQL watches this and takes in what gets compiled."""
    entries = [entry for name in BUILDS for entry in json.loads((OUT / name / "compile_commands.json").read_text())
               if entry["file"].startswith(f"{ROOT}/src/")]
    # One after another, because CodeQL's findings in headers depend on which file came first.
    return max(subprocess.run(get_command(entry), cwd=entry["directory"]).returncode for entry in entries)


def main():
    if sys.argv[1:] == ["--compile"]:
        return compile_all()

    OUT.mkdir(parents=True, exist_ok=True)
    with concurrent.futures.ThreadPoolExecutor() as pool:
        list(pool.map(generate_headers, BUILDS))
    database = OUT / "db"
    result = OUT / "findings.sarif"
    run(["codeql", "database", "create", database, "--overwrite", "--language=cpp", f"--source-root={ROOT}",
         f"--command={sys.executable} {pathlib.Path(__file__).resolve()} --compile"], OUT / "create.log")
    run(["codeql", "database", "analyze", database, f"{RULES}/codeql-suites/misra-cpp-default.qls", f"--additional-packs={RULES}",
         "--threads=12", "--format=sarif-latest", f"--output={result}"], OUT / "analyze.log")

    findings = read_findings(json.loads(result.read_text()), ROOT)
    left, unused = sort_out(findings, read_exceptions(ROOT / "scripts/misrazephyr.toml"))
    for finding in left:
        print(f"{finding.file}:{finding.line}: {finding.rule}: {finding.message[:200]}\n    {finding.source[:150]}")
    for problem in unused:
        print(f"Not needed any more in misrazephyr.toml: {problem.rule} for {problem.line}")
    print(f"{len(left)} findings, and {len(findings) - len(left)} that are excepted")
    return 1 if left or unused else 0


if __name__ == "__main__":
    sys.exit(main())
