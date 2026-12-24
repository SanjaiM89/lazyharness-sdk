#!/usr/bin/env python3
"""Check the port ledger against the upstream tree and C++ sources.

Usage: python3 tools/gate.py [check]

`check` fails when:
  * an upstream package source or test file is missing from the ledger,
  * a DONE row has no files or lists a missing C++ file,
  * a DONE C++ file still contains a stub marker,
  * a DONE upstream test has no matching Catch2 TEST_CASE.
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
UPSTREAM = ROOT.parent / "upstream"
LEDGER = ROOT / "ledger.tsv"

STUB_RE = re.compile(r"\bTODO\b|\bFIXME\b|\bXXX\b|(?i:\bunimplemented\b|\bnot implemented\b|\bstub\b)")

TEST_DECL_RES = [
    re.compile(r'\b(?:test|it)\s*\(\s*"((?:[^"\\]|\\.)*)"'),
    re.compile(r'\.effect\s*\(\s*"((?:[^"\\]|\\.)*)"'),
    re.compile(r'\btest\.each\s*\((?:[^()]|\([^()]*\))*\)\s*\(\s*"((?:[^"\\]|\\.)*)"'),
]


def unescape(text: str) -> str:
    try:
        # Let Python decode the common JS/C++ backslash escapes.
        return bytes(text, "utf-8").decode("unicode_escape")
    except UnicodeDecodeError:
        return text


def upstream_tests(path: Path) -> list[str]:
    source = path.read_text(encoding="utf-8", errors="ignore")
    names: list[str] = []
    for pattern in TEST_DECL_RES:
        for match in pattern.finditer(source):
            name = unescape(match.group(1))
            # Parameterized templates are not literal case names.
            if "%" in name or "$" in name:
                continue
            if name not in names:
                names.append(name)
    return names


def cpp_tests(paths: list[Path]) -> set[str]:
    names: set[str] = set()
    pattern = re.compile(r'TEST_CASE\s*\(\s*"((?:[^"\\]|\\.)*)"')
    for path in paths:
        source = path.read_text(encoding="utf-8", errors="ignore")
        for match in pattern.finditer(source):
            names.add(unescape(match.group(1)))
    return names


def check() -> list[str]:
    errors: list[str] = []
    rows: list[tuple[int, list[str]]] = []
    seen: dict[str, int] = {}
    for number, line in enumerate(LEDGER.read_text(encoding="utf-8").splitlines(), 1):
        if not line.strip():
            continue
        fields = line.split("\t")
        if len(fields) != 4:
            errors.append(f"ledger.tsv:{number}: expected 4 fields, found {len(fields)}")
            continue
        path, status, files, _notes = fields
        if status not in {"DONE", "TODO", "EXCLUDED"}:
            errors.append(f"ledger.tsv:{number}: unknown status {status!r} for {path}")
        if path in seen:
            errors.append(f"ledger.tsv:{number}: duplicate row for {path} (first at {seen[path]})")
        seen[path] = number
        rows.append((number, fields))

    # 1. Upstream source and test files must all be tracked in the ledger.
    packages = sorted({path.split("/")[1] for _, (path, *_rest) in rows if path.startswith("packages/")})
    for package in packages:
        base = UPSTREAM / "packages" / package
        if not base.is_dir():
            continue
        for file in sorted(base.rglob("*.ts")):
            rel = file.relative_to(UPSTREAM).as_posix()
            if "node_modules" in rel or rel.endswith((".d.ts", ".types.ts")):
                continue
            in_src = "/src/" in rel
            is_test = rel.endswith(".test.ts") or rel.endswith(".test.tsx")
            if not (in_src or is_test):
                continue
            if rel not in seen:
                errors.append(f"upstream file missing from ledger: {rel}")

    # 2. DONE rows: files exist, ledger paths exist upstream, no stubs, tests mirrored.
    for number, (path, status, files_field, _notes) in rows:
        if status == "EXCLUDED":
            continue
        if path.startswith("packages/") and not (UPSTREAM / path).exists():
            errors.append(f"ledger.tsv:{number}: upstream path does not exist: {path}")
        if status != "DONE":
            continue
        files = [part.strip() for part in files_field.split(",") if part.strip()]
        if not files:
            errors.append(f"ledger.tsv:{number}: DONE row has no C++ files: {path}")
            continue
        paths: list[Path] = []
        for rel in files:
            file = ROOT / rel
            if not file.exists():
                errors.append(f"ledger.tsv:{number}: DONE file missing: {rel} ({path})")
                continue
            paths.append(file)
            source = file.read_text(encoding="utf-8", errors="ignore")
            for match in STUB_RE.finditer(source):
                line_number = source.count("\n", 0, match.start()) + 1
                errors.append(f"{rel}:{line_number}: stub marker {match.group(0)!r} in DONE file ({path})")

        upstream_path = UPSTREAM / path
        if (path.endswith(".test.ts") or path.endswith(".test.tsx")) and upstream_path.exists():
            ported = cpp_tests(paths)
            for name in upstream_tests(upstream_path):
                if name not in ported:
                    errors.append(f"ledger.tsv:{number}: DONE test missing TEST_CASE {name!r} ({path})")

    return errors


def main() -> int:
    mode = sys.argv[1] if len(sys.argv) > 1 else "check"
    if mode != "check":
        print(f"gate.py: unknown mode {mode!r}", file=sys.stderr)
        return 2
    errors = check()
    if errors:
        for error in errors:
            print(error, file=sys.stderr)
        print(f"gate.py: {len(errors)} error(s)", file=sys.stderr)
        return 1
    print("gate.py: check passed")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
