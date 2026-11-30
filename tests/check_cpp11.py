"""Check first-party C++ sources with native Windows GCC in strict C++11 mode."""

import argparse
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import re
import subprocess


ROOT = Path(__file__).resolve().parents[1]


def translation_units(database, root):
    units = {}
    for entry in database:
        source = Path(entry["file"])
        if not source.is_absolute():
            source = Path(entry["directory"]) / source
        source = Path(os.path.abspath(source))
        try:
            relative = source.relative_to(root)
        except ValueError:
            continue
        if (relative.parts[0] != "src" or "third_party" in relative.parts
                or source.suffix not in {".cpp", ".cc", ".cxx"}):
            continue
        units[(source, entry["command"])] = entry
    return units


def gcc_command(entry, source, compiler):
    command = [str(compiler), "-std=c++11", "-pedantic-errors", "-fsyntax-only"]
    for option, path in re.findall(r'(?<!\S)(-external:I|-I)("[^"]+"|\S+)', entry["command"]):
        path = path.strip('"').replace("win32-msvc", "win32-g++")
        command += ["-isystem" if option == "-external:I" else "-I", path]
    for define in re.findall(r'(?<!\S)(?:-D|/D)([A-Za-z_]\w*(?:=\S+)?)', entry["command"]):
        if not define.startswith("CMAKE_INTDIR="):
            command.append("-D" + define)
    return [*command, str(source)]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compile-database", required=True, type=Path)
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--report", type=Path)
    parser.add_argument("--jobs", type=int, default=2)
    args = parser.parse_args()
    if args.jobs < 1:
        parser.error("--jobs must be positive.")
    if os.name != "nt":
        parser.error("This check requires native Windows GCC; it does not build Linux.")
    target = subprocess.check_output([str(args.compiler), "-dumpmachine"], text=True).strip()
    if "mingw32" not in target:
        parser.error(f"Expected a native Windows GCC target, found: {target}")
    database = json.loads(args.compile_database.read_text(encoding="utf-8-sig"))
    units = translation_units(database, ROOT)
    if not units:
        parser.error("The compile database contains no first-party C++ sources.")

    def check(unit):
        (source, _), entry = unit
        command = gcc_command(entry, source, args.compiler)
        result = subprocess.run(command, cwd=ROOT, capture_output=True, text=True)
        name = source.relative_to(ROOT).as_posix()
        return {"source": name, "output": entry.get("output"), "exit_code": result.returncode,
                "command": command, "stdout": result.stdout, "stderr": result.stderr}

    results = []
    with ThreadPoolExecutor(max_workers=args.jobs) as executor:
        for result in executor.map(check, units.items()):
            results.append(result)
            print(f"{'FAIL' if result['exit_code'] else 'PASS'}: {result['source']}", flush=True)
            if result["exit_code"]:
                print(result["stdout"] + result["stderr"], flush=True)
    if args.report:
        args.report.write_text(json.dumps(results, indent=2), encoding="utf-8")
    failed = sum(result["exit_code"] != 0 for result in results)
    source_count = len({result["source"] for result in results})
    print(f"Windows GCC C++11: {len(results)} target/source combinations, {source_count} sources, {failed} failures.")
    return int(failed != 0)


if __name__ == "__main__":
    raise SystemExit(main())
