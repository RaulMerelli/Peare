"""Check first-party C++ sources with native Windows GCC in strict C++11 mode."""

import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile
import time


ROOT = Path(__file__).resolve().parents[1]
CACHE_SCHEMA = 1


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


def sha256_file(path):
    digest = hashlib.sha256()
    with Path(path).open("rb") as source:
        for block in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def parse_dependencies(path):
    text = Path(path).read_text(encoding="utf-8", errors="strict")
    text = text.replace("\\\r\n", " ").replace("\\\n", " ")
    if ":" not in text:
        raise ValueError(f"Invalid GCC dependency file: {path}")
    raw = text.split(":", 1)[1]
    dependencies = []
    token = []
    index = 0
    while index < len(raw):
        character = raw[index]
        if character == "\\" and index + 1 < len(raw):
            following = raw[index + 1]
            if following.isspace() or following in "#$\\":
                token.append(following)
                index += 2
                continue
            token.append("\\")
        elif character.isspace():
            if token:
                dependencies.append("".join(token))
                token = []
            index += 1
            continue
        else:
            token.append(character)
        index += 1
    if token:
        dependencies.append("".join(token))
    if not dependencies:
        raise ValueError(f"GCC reported no dependencies: {path}")
    return sorted({os.path.normcase(os.path.abspath(item)) for item in dependencies})


def toolchain_identity(compiler):
    compiler = Path(compiler).resolve()
    frontend = Path(subprocess.check_output(
        [str(compiler), "-print-prog-name=cc1plus"], text=True).strip()).resolve()
    return {
        "path": os.path.normcase(str(compiler)),
        "sha256": sha256_file(compiler),
        "frontend": os.path.normcase(str(frontend)),
        "frontend_sha256": sha256_file(frontend),
        "specs_sha256": hashlib.sha256(subprocess.check_output([str(compiler), "-dumpspecs"])).hexdigest(),
        "checker_sha256": sha256_file(__file__),
        "target": subprocess.check_output([str(compiler), "-dumpmachine"], text=True).strip(),
        "version": subprocess.check_output([str(compiler), "--version"], text=True).splitlines()[0],
    }


def unit_key(source, command, toolchain):
    material = json.dumps({"source": str(source), "command": command, "toolchain": toolchain},
                          sort_keys=True, separators=(",", ":")).encode("utf-8")
    return hashlib.sha256(material).hexdigest()


def valid_cached_unit(row, command, toolchain, digest_cache):
    if not isinstance(row, dict):
        return False
    if row.get("exit_code") != 0 or row.get("command") != command or row.get("toolchain") != toolchain:
        return False
    dependencies = row.get("dependencies")
    if not isinstance(dependencies, dict) or not dependencies:
        return False
    for path, expected in dependencies.items():
        if not isinstance(path, str) or not isinstance(expected, str):
            return False
        try:
            actual = digest_cache.get(path)
            if actual is None:
                actual = sha256_file(path)
                digest_cache[path] = actual
        except (OSError, ValueError):
            return False
        if actual != expected:
            return False
    return True


def compile_unit(source, command, toolchain, cache_dir):
    cache_dir.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(prefix="cpp11-", suffix=".d", dir=cache_dir,
                                     delete=False) as dependency_file:
        dependency_path = Path(dependency_file.name)
    compile_command = command[:-1] + ["-MD", "-MF", str(dependency_path), "-MT", "peare-cpp11-check",
                                      command[-1]]
    try:
        result = subprocess.run(compile_command, cwd=ROOT, capture_output=True, text=True)
        dependencies = parse_dependencies(dependency_path) if result.returncode == 0 else []
        hashes = {path: sha256_file(path) for path in dependencies}
        return {"command": command, "toolchain": toolchain,
                "dependencies": hashes, "exit_code": result.returncode,
                "stdout": result.stdout, "stderr": result.stderr}, result
    finally:
        dependency_path.unlink(missing_ok=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compile-database", required=True, type=Path)
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--report", type=Path)
    parser.add_argument("--cache", type=Path)
    parser.add_argument("--jobs", type=int, default=min(6, max(1, (os.cpu_count() or 2) // 2)))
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

    cache_file = args.cache
    cached_units = {}
    if cache_file and cache_file.is_file():
        try:
            cached = json.loads(cache_file.read_text(encoding="utf-8"))
            if cached.get("schema") == CACHE_SCHEMA:
                candidate = cached.get("units", {})
                if isinstance(candidate, dict):
                    cached_units = candidate
        except (OSError, ValueError):
            cached_units = {}
    toolchain = toolchain_identity(args.compiler)
    digest_cache = {}
    started_at = time.perf_counter()
    def check(unit):
        (source, _), entry = unit
        command = gcc_command(entry, source, args.compiler)
        name = source.relative_to(ROOT).as_posix()
        key = unit_key(source, command, toolchain)
        cached_row = cached_units.get(key)
        if cached_row and valid_cached_unit(cached_row, command, toolchain, digest_cache):
            result = {"source": name, "output": entry.get("output"), "exit_code": 0,
                      "command": command, "stdout": "", "stderr": "", "cache_hit": True}
            return key, result, cached_row
        try:
            row, process = compile_unit(source, command, toolchain, cache_file.parent if cache_file else ROOT / "tmp")
        except (OSError, ValueError) as error:
            row = {"command": command, "toolchain": toolchain, "dependencies": {},
                   "exit_code": 1, "stdout": "", "stderr": str(error)}
            process = None
        result = {"source": name, "output": entry.get("output"), "exit_code": row["exit_code"],
                  "command": command, "stdout": row["stdout"], "stderr": row["stderr"],
                  "cache_hit": False}
        return key, result, row

    results = []
    updates = {}
    with ThreadPoolExecutor(max_workers=args.jobs) as executor:
        for result in executor.map(check, units.items()):
            key, report, row = result
            results.append(report)
            if row["exit_code"] == 0:
                updates[key] = row
            state = " (cached)" if report["cache_hit"] else ""
            print(f"{'FAIL' if report['exit_code'] else 'PASS'}: {report['source']}{state}", flush=True)
            if report["exit_code"]:
                print(report["stdout"] + report["stderr"], flush=True)
    if cache_file and updates != cached_units:
        cache_file.parent.mkdir(parents=True, exist_ok=True)
        temporary = cache_file.with_suffix(cache_file.suffix + ".new")
        temporary.write_text(json.dumps({"schema": CACHE_SCHEMA, "units": updates}, separators=(",", ":")),
                             encoding="utf-8")
        temporary.replace(cache_file)
    if args.report:
        args.report.write_text(json.dumps(results, indent=2), encoding="utf-8")
    failed = sum(result["exit_code"] != 0 for result in results)
    source_count = len({result["source"] for result in results})
    cache_hits = sum(result.get("cache_hit", False) for result in results)
    elapsed = time.perf_counter() - started_at
    print(f"Windows GCC C++11: {len(results)} target/source combinations, {source_count} sources, "
          f"{failed} failures, {cache_hits} cached, {elapsed:.1f}s elapsed.")
    return int(failed != 0)


if __name__ == "__main__":
    raise SystemExit(main())
