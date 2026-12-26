# SPDX-License-Identifier: MIT
"""Tests of how scripts/misrazephyr.py sorts CodeQL's findings.

    pytest tests/misra
"""

import pathlib
import sys

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))

import misrazephyr  # noqa: E402
from misrazephyr import Finding, Problem  # noqa: E402

SOURCE = """LOG_INF("Hello");
int value = 010;
"""


@pytest.fixture
def root(tmp_path):
    (tmp_path / "src").mkdir()
    (tmp_path / "src/file.cpp").write_text(SOURCE)
    return tmp_path


def make_sarif(*results):
    """Each result: the rule's number, the file and the line."""
    rules = [{"id": f"cpp/{rule}", "properties": {"tags": ["maintainability", f"external/misra/id/rule-{rule.replace('.', '-')}"]}}
             for rule in {result[0] for result in results}]
    return {"runs": [{
        "tool": {"driver": {"name": "CodeQL"}, "extensions": [{"rules": rules}]},
        "results": [{"ruleId": f"cpp/{rule}", "message": {"text": "Wrong.\nVery"},
                     "locations": [{"physicalLocation": {"artifactLocation": {"uri": file}, "region": {"startLine": line}}}]}
                    for rule, file, line in results]}]}


def log_exception(**changes):
    return {"rules": ["5.13.7"], "line": r"\bLOG_INF\(", "reason": "Zephyr's macro"} | changes


def test_reads_the_findings_in_our_code_only(root):
    sarif = make_sarif(("5.13.3", "src/file.cpp", 2), ("6.7.2", "file:/workspaces/zephyr/include/zephyr/kernel.h", 5), ("6.7.2", "tests/a.cpp", 5))
    assert misrazephyr.read_findings(sarif, root) == [Finding("src/file.cpp", 2, "5.13.3", "Wrong. Very", "int value = 010;")]


def test_the_same_finding_from_two_builds_counts_once(root):
    sarif = make_sarif(("5.13.3", "src/file.cpp", 2), ("5.13.3", "src/file.cpp", 2))
    assert len(misrazephyr.read_findings(sarif, root)) == 1


def test_an_exception_needs_both_the_rule_and_the_line(root):
    findings = misrazephyr.read_findings(make_sarif(("5.13.7", "src/file.cpp", 1), ("6.7.2", "src/file.cpp", 1), ("5.13.7", "src/file.cpp", 2)), root)
    left, unused = misrazephyr.sort_out(findings, [log_exception()])
    assert [(finding.rule, finding.line) for finding in left] == [("6.7.2", 1), ("5.13.7", 2)]
    assert not unused


def test_an_exception_can_be_for_one_file(root):
    findings = misrazephyr.read_findings(make_sarif(("5.13.7", "src/file.cpp", 1)), root)
    assert misrazephyr.sort_out(findings, [log_exception(file="src/file.cpp")]) == ([], [])
    left, unused = misrazephyr.sort_out(findings, [log_exception(file="src/other.cpp")])
    assert len(left) == 1
    assert len(unused) == 1


def test_names_each_rule_that_an_exception_no_longer_needs(root):
    findings = misrazephyr.read_findings(make_sarif(("5.13.7", "src/file.cpp", 1)), root)
    left, unused = misrazephyr.sort_out(findings, [log_exception(rules=["5.13.7", "8.2.5"])])
    assert not left
    assert unused == [Problem("8.2.5", r"\bLOG_INF\(")]


def test_every_exception_in_the_list_has_a_reason():
    exceptions = misrazephyr.read_exceptions(ROOT / "scripts/misrazephyr.toml")
    assert exceptions
    for exception in exceptions:
        assert exception["reason"].strip()
        assert exception["rules"]


def test_compiles_as_the_firmware_does_except_for_what_gets_in_the_way():
    entry = {"directory": "/build", "file": "/project/src/main.cpp",
             "command": "/usr/bin/g++ -DA=\\\"b\\\" -fno-exceptions -fsanitize=address,undefined -fstack-usage -m32 -o main.obj -c /project/src/main.cpp"}
    assert misrazephyr.get_command(entry) == ["/usr/bin/g++", '-DA="b"', "-m32", "-c", "/project/src/main.cpp", "-fsyntax-only"]
