"""Cache successful local gate phases by their inputs and runtime artifacts."""

import argparse
import codecs
import hashlib
import importlib.metadata
import json
import os
from pathlib import Path
import platform
import re
import shutil
import subprocess
import sys
import xml.etree.ElementTree as ET


ROOT = Path(__file__).resolve().parents[1]
CACHE = ROOT / "tmp/local-gate-cache"
PHASES = ("windows", "cpp11", "android", "tests", "apk")
RUNTIME = ["build-windows/Release/" + name for name in
           ("Peare.exe", "PeareOpener.dll", "PeareDecoder.dll", "PeareWriter.dll")]
APK = "build-android/android-build/build/outputs/apk/debug/android-build-debug.apk"
NATIVE_PHASES = {"windows", "cpp11", "android"}
CONTROL_INPUTS = {"tools/build/verify_local.ps1", "tests/local_gate_cache.py"}


def digest(path):
    with Path(path).open("rb") as source:
        return hashlib.file_digest(source, "sha256").hexdigest()


def selected(name, phase):
    driver = name in CONTROL_INPUTS
    compiled = name == "CMakeLists.txt" or name.startswith(("src/", "cmake/"))
    assets = name.startswith("resources/") and not name.endswith((".md", ".gif"))
    if phase in {"windows", "android"}:
        script = "tools/build/build_windows.bat" if phase == "windows" else "tools/build/build_android.cmd"
        return compiled or assets or name == script
    if phase == "cpp11":
        return compiled or name == "tests/check_cpp11.py"
    return driver or name.startswith(("tests/", "tools/", "resources/", "docs/")) or compiled or name in {
        "README.md", "Settings.ini", ".gitattributes"}


def runtime_environment(environment):
    ignored = {"PEARE_NO_PAUSE", "PEARE_REUSE_ANDROID_BUILD", "PEARE_ANDROID_PLATFORM",
               "PEARE_ANDROID_RELEASE", "PEARE_LOCAL_GATE", "QT_HOST_PATH"}
    return {name: hashlib.sha256(value.encode()).hexdigest()
            for name, value in sorted(environment.items())
            if name.startswith(("PEARE_", "QT_")) and name not in ignored}


def comparable_state(state, phase):
    if phase not in NATIVE_PHASES:
        return state
    return {**state, "inputs": {name: value for name, value in state["inputs"].items()
                               if name not in CONTROL_INPUTS}}


def input_state(phase):
    output = subprocess.check_output(
        ["git", "ls-files", "--cached", "--others", "--exclude-standard", "-z"], cwd=ROOT)
    names = sorted({name.decode("utf-8") for name in output.split(b"\0") if name})
    inputs = {name: digest(ROOT / name) for name in names if selected(name, phase)}
    context = {"schema": 1, "python": sys.version, "executable": sys.executable, "platform": platform.platform()}
    for tool in ("cmake.exe", "ninja.exe", "g++.exe", "powershell.exe"):
        path = shutil.which(tool)
        if not path and tool == "g++.exe" and Path("C:/mingw64/bin/g++.exe").is_file():
            path = "C:/mingw64/bin/g++.exe"
        if path:
            inputs["tool:" + os.path.normcase(path)] = digest(path)
    for name in ("bin/qmake.exe", "bin/Qt5Core.dll", "bin/Qt5Gui.dll", "bin/Qt5Widgets.dll"):
        path = Path("C:/Qt/5.15.2/msvc2019_64") / name
        if path.is_file():
            inputs["qt:" + name] = digest(path)
    qt_headers = [Path("C:/Qt/5.15.2/msvc2019_64/include")]
    if phase in {"android", "apk"}:
        qt_headers.append(Path("C:/Qt/6.7.3/android_arm64_v8a/include"))
    context["qt_headers"] = sorted((str(file), file.stat().st_size, file.stat().st_mtime_ns)
                                   for directory in qt_headers if directory.is_dir()
                                   for file in directory.rglob("*") if file.is_file())
    if phase in {"tests", "apk"}:
        for package in ("pytest", "zstandard"):
            context[package] = importlib.metadata.version(package)
        context["plugins"] = sorted((entry.name, entry.dist.version)
                                    for entry in importlib.metadata.entry_points(group="pytest11"))
        context.update(runtime_environment(os.environ))
        inputs.update({name: digest(ROOT / name) for name in RUNTIME})
    if phase in {"android", "apk"}:
        inputs[APK] = digest(ROOT / APK)
    if phase == "windows":
        inputs.update({name: digest(ROOT / name) for name in RUNTIME})
    for cache in (("build-android/CMakeCache.txt",) if phase in {"android", "apk"}
                  else ("build-windows/CMakeCache.txt",)):
        inputs[cache] = digest(ROOT / cache)
        for line in (ROOT / cache).read_text(encoding="utf-8-sig").splitlines():
            key, _, value = line.partition("=")
            if key.partition(":")[0] in {"CMAKE_C_COMPILER", "CMAKE_CXX_COMPILER", "CMAKE_LINKER"}:
                if Path(value).is_file():
                    inputs["compiler:" + value] = digest(value)
    if phase == "tests":
        data = []
        for path in (ROOT / "tmp").iterdir():
            if path.name.startswith(("ci-", "local-gate", "test-output", "powershell")) or path.name == "GUI_GOAL_HANDOFF.md":
                continue
            for file in ([path] if path.is_file() else path.rglob("*")):
                if file.is_file():
                    info = file.stat()
                    data.append((file.relative_to(ROOT).as_posix(), info.st_size, info.st_mtime_ns))
        fonts = Path(os.environ.get("WINDIR", "C:/Windows")) / "Fonts"
        if fonts.is_dir():
            for file in fonts.iterdir():
                if file.is_file():
                    info = file.stat()
                    data.append((str(file), info.st_size, info.st_mtime_ns))
        context["sample_metadata"] = sorted(data)
    return {"inputs": inputs, "context": context}


def state_digest(state):
    return hashlib.sha256(json.dumps(state, sort_keys=True).encode()).hexdigest()


def fingerprint(phase):
    return state_digest(input_state(phase))


def collection_ids(path):
    names = set()
    for line in path.read_text(encoding="utf-8-sig").splitlines():
        name = line.strip().replace("\\", "/")
        if re.match(r"^\S+\.py::", name):
            names.add(name if name.startswith("tests/") else "tests/" + name)
    return names


def report_ids(paths):
    names = set()
    for path in paths:
        for case in ET.parse(path).getroot().iter("testcase"):
            module = case.attrib["classname"].replace(".", "/")
            if not module.startswith("tests/"):
                module = "tests/" + module
            names.add((module + ".py::" + case.attrib["name"]).replace("\\", "/"))
    return names


def successful_evidence(path):
    if path.suffix == ".xml":
        suites = ET.parse(path).getroot()
        return bool(list(suites.iter("testcase"))) and not any(
            node.tag in {"failure", "error"} for node in suites.iter())
    if path.suffix == ".json":
        data = json.loads(path.read_text(encoding="utf-8-sig"))
        return isinstance(data, list) and bool(data) and all(row.get("exit_code") == 0 for row in data)
    data = path.read_bytes()
    encoding = "utf-16" if data.startswith((codecs.BOM_UTF16_LE, codecs.BOM_UTF16_BE)) else "utf-8-sig"
    text = data.decode(encoding, errors="replace")
    return "=== BUILD COMPLETED ===" in text or "=== ANDROID BUILD SUCCEEDED ===" in text


def cpp11_commands(compiler):
    from check_cpp11 import gcc_command, translation_units
    database = json.loads(subprocess.check_output(
        ["ninja", "-C", "build-windows", "-f", "build-Release.ninja", "-t", "compdb"], cwd=ROOT))
    return {(source.relative_to(ROOT).as_posix(), tuple(gcc_command(entry, source, compiler)))
            for (source, _), entry in translation_units(database, ROOT).items()}


def save(phase, evidence, collection=None):
    evidence = [path.resolve() for path in evidence]
    if not evidence or not all(successful_evidence(path) for path in evidence):
        raise ValueError("Only successful evidence can create a cache entry.")
    if phase == "cpp11":
        rows = json.loads(evidence[0].read_text(encoding="utf-8-sig"))
        actual = {(row["source"], tuple(row["command"])) for row in rows}
        if actual != cpp11_commands(rows[0]["command"][0]):
            raise ValueError("C++11 evidence does not cover the current compiler commands.")
        checked = evidence[0].stat().st_mtime_ns
        for directory in (ROOT / "src", ROOT / "cmake"):
            if any(path.is_file() and path.stat().st_mtime_ns > checked for path in directory.rglob("*")):
                raise ValueError("C++11 inputs changed after the recorded check.")
    if phase == "tests":
        expected = collection_ids(collection) if collection else set()
        covered = report_ids(evidence)
        if not expected or not expected <= covered:
            raise ValueError(f"Test evidence is incomplete: {sorted(expected - covered)[:10]}")
    state = input_state(phase)
    record = {"phase": phase, "fingerprint": state_digest(state), "state": state,
              "evidence": {str(path): digest(path) for path in evidence}}
    if collection:
        record["collection"] = sorted(collection_ids(collection))
    CACHE.mkdir(parents=True, exist_ok=True)
    path = CACHE / (phase + ".json")
    temporary = path.with_suffix(".new")
    temporary.write_text(json.dumps(record, indent=2), encoding="utf-8")
    temporary.replace(path)


def reusable(phase, collection=None):
    try:
        record = json.loads((CACHE / (phase + ".json")).read_text(encoding="utf-8"))
        current = input_state(phase)
        previous = record.get("state")
        if previous is None or record["fingerprint"] != state_digest(previous):
            return False
        previous = comparable_state(previous, phase)
        if state_digest(previous) != state_digest(current):
            changed = [name for section in ("inputs", "context") for name, value in current[section].items()
                       if previous.get(section, {}).get(name) != value]
            print(f"Changed {phase} inputs: {changed[:8]}")
            return False
        return (record["phase"] == phase
                and (phase != "tests" or bool(collection) and
                     record.get("collection") == sorted(collection_ids(collection)))
                and bool(record["evidence"]) and all(
                    digest(path) == expected for path, expected in record["evidence"].items()))
    except (OSError, ValueError, KeyError):
        return False


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("check", "record"))
    parser.add_argument("phase", choices=PHASES)
    parser.add_argument("--evidence", type=Path, action="append", default=[])
    parser.add_argument("--collection", type=Path)
    args = parser.parse_args()
    if args.action == "record":
        save(args.phase, args.evidence, args.collection)
        print(f"Saved verified {args.phase} inputs and evidence.")
        return 0
    valid = reusable(args.phase, args.collection)
    print(f"{'Reusing valid' if valid else 'No valid cached'} {args.phase} result.")
    return 0 if valid else 1


if __name__ == "__main__":
    raise SystemExit(main())
