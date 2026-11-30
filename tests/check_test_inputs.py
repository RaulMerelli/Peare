"""Reject CI fixture inputs that a Git checkout cannot reproduce."""

import json
from pathlib import Path
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[1]


def check_inputs(root, tracked):
    failures = set()
    directories = [root / "tests/fixtures", root / "tests/abi_fonts/fixtures"]
    directories.extend((root / "tests/formats").glob("*/fixtures"))
    for directory in directories:
        for path in directory.rglob("*"):
            if path.is_file() and path.relative_to(root).as_posix() not in tracked:
                failures.add(f"Fixture is not in the Git index: {path.relative_to(root).as_posix()}")
    for name in tracked:
        if name.startswith(("tests/formats/", "tests/fixtures/", "tests/abi_fonts/fixtures/")):
            if not (root / name).is_file():
                failures.add(f"Tracked test input is missing: {name}")
        path = root / name
        if not name.startswith("tests/formats/") or path.suffix != ".json" or not path.is_file():
            continue
        if path.parent.name == "expected":
            fixture_dir = path.parent.parent / "fixtures"
            candidates = [item for item in fixture_dir.iterdir() if item.is_file()
                          and (item.name == path.stem or item.stem == path.stem)] if fixture_dir.is_dir() else []
            if not any(item.relative_to(root).as_posix() in tracked for item in candidates):
                failures.add(f"Golden result has no tracked fixture: {name}")
        else:
            cases = json.loads(path.read_text(encoding="utf-8-sig"))
            if not isinstance(cases, list):
                continue
            for case in cases:
                source = case.get("source") if isinstance(case, dict) else None
                if not isinstance(source, str) or not source.startswith(("tests/", "resources/")):
                    continue
                if source not in tracked or not (root / source).is_file():
                    failures.add(f"Manifest source is not a tracked file: {source} ({name})")
    return sorted(failures)


def main():
    output = subprocess.check_output(["git", "ls-files", "--cached", "-z"], cwd=ROOT)
    tracked = {name.decode("utf-8") for name in output.split(b"\0") if name}
    failures = check_inputs(ROOT, tracked)
    for failure in failures:
        print(failure, file=sys.stderr)
    if failures:
        return 1
    print("CI fixture inputs are present in the Git index.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
