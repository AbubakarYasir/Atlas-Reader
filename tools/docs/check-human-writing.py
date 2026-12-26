#!/usr/bin/env python3
"""Fails when Atlas text reads like generated filler.

The owner's rule (2026-12-10): nothing in Atlas may read or look AI-made, in
the app, the docs, the code comments or the commit messages. This check
catches the patterns that can be caught mechanically; the rest is the review
in AGENTS.md section 9.

Checked:
- the em dash (U+2014) in prose: Markdown, interface strings, code comments,
  installer and workflow text. Use a comma, colon, parentheses or two
  sentences. String literals in code are data (test titles) and not checked.
- prose (Markdown, interface strings, code comments): stock AI words and
  phrases, listed below with what to write instead.

Not checked: docs/history (frozen), test fixtures (their text is data),
licence texts and generated files.

Usage: python tools/docs/check-human-writing.py [--commit-message FILE [--message-only]]
The commit-msg hook in tools/git-hooks runs the message check on every commit.
"""

from __future__ import annotations

import argparse
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]

SKIP_PREFIXES = ("docs/history/", "tests/fixtures/", "third_party/", "vcpkg/")
SKIP_NAMES = {"check-human-writing.py", "OFL.txt", "LICENSE", "LICENSE.txt", "THIRD_PARTY_NOTICES.txt"}
TEXT_SUFFIXES = {".md", ".txt", ".qml", ".js", ".cpp", ".h", ".hpp", ".py", ".ps1", ".psm1",
                 ".cmake", ".yml", ".yaml", ".json", ".iss", ".rc", ".in"}
PROSE_SUFFIXES = {".md"}
PROSE_FILES = {"qml/i18n/Strings.js"}
COMMENT = re.compile(r"(?://|#)\s?(.*)$")

# word or phrase -> what to write instead
BANNED = {
    r"\bdelv(e|es|ing)\b": "look at, go into",
    r"\bpivotal\b": "important, or say why",
    r"\btestament to\b": "shows",
    r"\bshowcas(e|es|ing)\b": "show",
    r"\bfoster(s|ing)?\b": "build, help",
    r"\bunderscor(e|es|ing) (the|that|how)\b": "show",
    r"\btapestry\b": "mix",
    r"\b(the )?(digital |software |evolving )landscape\b": "say what you mean",
    r"\bserves as\b": "is",
    r"\bstands as\b": "is",
    r"\bseamless(ly)?\b": "say what works",
    r"\brobust\b": "say what it survives",
    r"\bleverag(e|es|ing)\b": "use",
    r"\butiliz(e|es|ing|ation)\b": "use",
    r"\bin conclusion\b": "end without a summary",
    r"\bcertainly!": "drop it",
    r"\bi hope this helps\b": "drop it",
    r"\bnot (just|only) .{1,60}?\bbut( also)?\b": "say the one thing",
    r"\bnot just\b": "say the one thing",
    r"\bcutting[- ]edge\b": "new, or name it",
    r"\belevat(e|es|ing)\b": "improve",
    r"\bempower(s|ing)?\b": "let, help",
    r"\bcrucial\b": "important, or say why",
    r"\bvibrant\b": "bright, or drop it",
    r"\bmeticulous(ly)?\b": "careful",
    r"\bstreamlin(e|ed|es|ing)\b": "simplify",
    r"\bholistic\b": "whole",
    r"\bnestled\b": "is in",
    r"\bboasts\b": "has",
    r"\brealm\b": "area",
    r"\bgame[- ]chang(er|ing)\b": "say what changed",
    r"\bit'?s worth noting\b": "drop it",
    r"\bin today'?s\b": "drop it",
    r"\bplays a (key|vital|crucial) role\b": "say what it does",
    r"\bnavigat(e|ing) the complexities\b": "say what is hard",
    r"\bunlock(s|ing)? the\b": "say what it allows",
}
BANNED_RE = [(re.compile(p, re.IGNORECASE), fix) for p, fix in BANNED.items()]
ALLOW = "human-writing: allow"


def tracked_files() -> list[str]:
    out = subprocess.run(["git", "ls-files"], cwd=ROOT, capture_output=True, text=True, check=True)
    return [line for line in out.stdout.splitlines() if line]


def is_prose_file(path: str) -> bool:
    return Path(path).suffix in PROSE_SUFFIXES | {".txt", ".iss", ".yml", ".yaml"} or path in PROSE_FILES


def prose_parts(path: str, line: str) -> list[str]:
    suffix = Path(path).suffix
    if suffix in PROSE_SUFFIXES or path in PROSE_FILES:
        return [line]
    match = COMMENT.search(line)
    return [match.group(1)] if match and suffix in {".qml", ".js", ".cpp", ".h", ".hpp", ".py", ".ps1"} else []


def check_text(name: str, text: str, prose_everywhere: bool = False) -> list[str]:
    problems = []
    in_code_block = False
    for number, line in enumerate(text.splitlines(), 1):
        if line.lstrip().startswith("```"):
            in_code_block = not in_code_block
        if ALLOW in line:
            continue
        # In code only comments are prose; string literals may hold test data.
        checked = line if prose_everywhere or is_prose_file(name) else " ".join(prose_parts(name, line))
        if "\u2014" in checked:
            problems.append(f"{name}:{number}: em dash; use a comma, colon, parentheses or two sentences")
        if in_code_block:
            continue
        parts = [line] if prose_everywhere else prose_parts(name, line)
        for part in parts:
            for pattern, fix in BANNED_RE:
                found = pattern.search(part)
                if found:
                    problems.append(f"{name}:{number}: '{found.group(0)}' reads as filler; {fix}")
    return problems


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--commit-message", type=Path, help="also check one commit message")
    parser.add_argument("--message-only", action="store_true", help="check only the commit message")
    args = parser.parse_args()

    problems: list[str] = []
    for path in ([] if args.message_only else tracked_files()):
        if path.startswith(SKIP_PREFIXES) or Path(path).name in SKIP_NAMES:
            continue
        if Path(path).suffix not in TEXT_SUFFIXES:
            continue
        try:
            text = (ROOT / path).read_text(encoding="utf-8")
        except (UnicodeDecodeError, FileNotFoundError):
            continue
        problems += check_text(path, text)
    if args.commit_message:
        message = "\n".join(line for line in args.commit_message.read_text(encoding="utf-8").splitlines()
                            if not line.startswith("#"))
        problems += check_text("commit message", message, True)

    if problems:
        print("Human-writing check FAILED:")
        print("\n".join(f"  {p}" for p in problems))
        return 1
    print("Human-writing check PASS.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
