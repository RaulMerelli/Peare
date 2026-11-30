import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

import pytest

from test_gui_archive_test import _qt_environment
from test_writer import _seven_zip_executable


@pytest.mark.parametrize("scale", ["1", "1.5"])
def test_gui_uses_association_icon_family(peare_gui_path, tmp_path, scale):
    root = Path(__file__).resolve().parents[1]
    environment = _qt_environment(root, peare_gui_path)
    environment["QT_SCALE_FACTOR"] = scale
    result = subprocess.run(
        [str(peare_gui_path), "--gui-icons-test", str(tmp_path / "icons.png")],
        capture_output=True, text=True, env=environment,
        timeout=30, check=False, cwd=tmp_path,
    )
    assert result.returncode == 0, result.stdout + result.stderr
    assert "GUI icon family passed: 21 assets, 10 commands, 7 association categories" in result.stdout
    assert "System file icons, resource cache and configured overrides passed" in result.stdout
    assert "Toolbar split-menu rendering passed" in result.stdout


@pytest.mark.skipif(sys.platform != "win32", reason="Windows resource icons only")
@pytest.mark.parametrize("path_mode", ["absolute", "relative"])
def test_startup_icons_load_in_background(peare_gui_path, tmp_path, path_mode):
    executable = peare_gui_path.resolve()
    launch_path = str(executable) if path_mode == "absolute" else os.path.relpath(executable, Path.cwd())
    settings_file = tmp_path / "startup-icons.ini"
    settings_file.write_text(
        "[RT_FOLDER_CLOSE]\n"
        f"path={executable.as_posix()}\n"
        "ordinal=IDI_ICON1\n"
        "iconExt=folder_close\n",
        encoding="utf-8")
    plugin_name = "qoffscreen.dll"
    plugin_dir = os.environ.get("QT_QPA_PLATFORM_PLUGIN_PATH")
    if plugin_dir:
        plugin_dir = Path(plugin_dir)
    else:
        repo_root = Path(__file__).resolve().parents[1]
        candidates = [repo_root / "build-windows" / "test-plugins" / "platforms",
                      peare_gui_path.resolve().parent / "platforms"]
        plugin_dir = next((path for path in candidates
                           if (path / plugin_name).is_file()), candidates[-1])

    environment = dict(os.environ)
    environment["QT_QPA_PLATFORM"] = "offscreen"
    environment["QT_QPA_PLATFORM_PLUGIN_PATH"] = str(plugin_dir.resolve())
    result = subprocess.run(
        [launch_path, "--startup-icons-test", str(settings_file)],
        capture_output=True,
        text=True,
        env=environment,
        timeout=30,
        check=False, cwd=tmp_path)

    assert result.returncode == 0, result.stdout + result.stderr
    match = re.search(r"Loaded configured icons: (\d+)", result.stdout)
    assert match and int(match.group(1)) == 1, result.stdout + result.stderr


@pytest.mark.parametrize("source_kind", ["windows", "os2"])
def test_configured_icon_sources_and_shared_identifiers(peare_gui_path, tmp_path, source_kind):
    root = Path(__file__).resolve().parents[1]
    if source_kind == "windows":
        source = root / "tests" / "formats" / "pe" / "fixtures" / "MerelliBattleShip.exe"
        sections = [("RT_FOLDER_OPEN", "32512"), ("RT_FOLDER_CLOSE", "#32512"), ("RT_GROUP_ICON", "32512")]
    else:
        value = os.environ.get("PEARE_GUI_OS2_ICON_SOURCE")
        if not value:
            pytest.skip("Set PEARE_GUI_OS2_ICON_SOURCE to an authentic OS/2 module with RT_POINTER #1")
        source = Path(value)
        sections = [("RT_FOLDER_OPEN", "1"), ("RT_FOLDER_CLOSE", "#1"), ("RT_POINTER", "1")]
    assert source.is_file()
    before = hashlib.sha256(source.read_bytes()).digest()
    settings_file = tmp_path / "configured-icons.ini"
    settings_file.write_text("".join(
        f"[{section}]\npath={source.as_posix()}\nordinal={identifier}\n"
        for section, identifier in sections), encoding="utf-8")
    result = subprocess.run(
        [str(peare_gui_path), "--startup-icons-test", str(settings_file)],
        capture_output=True, text=True, env=_qt_environment(root, peare_gui_path),
        timeout=45, check=False, cwd=tmp_path,
    )
    assert result.returncode == 0, result.stdout + result.stderr
    assert "Loaded configured icons: 3" in result.stdout, result.stdout + result.stderr
    assert hashlib.sha256(source.read_bytes()).digest() == before


@pytest.mark.parametrize("kind", ["local", "zip", "7z"])
@pytest.mark.parametrize("scale", ["1", "1.5"])
@pytest.mark.parametrize("source_kind", ["windows", "os2"])
def test_executable_list_icons_use_original_resources(peare_gui_path, tmp_path, kind, scale, source_kind):
    root = Path(__file__).resolve().parents[1]
    os2_source = os.environ.get("PEARE_GUI_OS2_ICON_SOURCE")
    if source_kind == "os2" and not os2_source:
        pytest.skip("Set PEARE_GUI_OS2_ICON_SOURCE to an authentic OS/2 icon module")
    inputs = tmp_path / "inputs"
    inputs.mkdir()
    windows = root / "tests/formats/pe/fixtures/MerelliBattleShip.exe"
    originals = [windows, Path(os2_source) if source_kind == "os2" else windows, root / "README.md"]
    original_hashes = [hashlib.sha256(path.read_bytes()).digest() for path in originals]
    for source, name in zip(originals, ["windows.exe", "os2.exe", "plain.exe"]):
        shutil.copyfile(source, inputs / name)
    source = inputs
    if kind != "local":
        tool = _seven_zip_executable()
        if not tool:
            pytest.skip("Independent 7-Zip is required for executable-icon archive samples")
        source = tmp_path / ("executables." + kind)
        result = subprocess.run([tool, "a", "-t" + kind, str(source), "."], cwd=inputs,
                                capture_output=True, text=True, timeout=30, check=False)
        assert result.returncode == 0, result.stdout + result.stderr
    paths = sorted(path for path in inputs.iterdir() if path.is_file())
    if kind != "local":
        paths.append(source)
    before = {str(path): hashlib.sha256(path.read_bytes()).digest() for path in paths}
    report_path = tmp_path / "icons.json"
    environment = _qt_environment(root, peare_gui_path)
    environment["QT_SCALE_FACTOR"] = scale
    result = subprocess.run([
        str(peare_gui_path), "--gui-test-executable-icons", str(source), str(inputs), str(report_path),
        str(tmp_path / "executable-icons.png")], env=environment, cwd=tmp_path,
        capture_output=True, text=True, timeout=60, check=False)
    assert result.returncode == 0, result.stdout + result.stderr
    assert "Executable Windows/OS2 icons, GUI routing and cache reuse passed" in result.stdout
    states = json.loads(report_path.read_text(encoding="utf-8"))
    assert len(states) == 3 and all(row["pixels_match"] and row["preview_deferred"] for row in states)
    assert all(row["cache_reused"] for row in states[1:])
    assert {str(path): hashlib.sha256(path.read_bytes()).digest() for path in paths} == before
    assert [hashlib.sha256(path.read_bytes()).digest() for path in originals] == original_hashes


@pytest.mark.parametrize("view", ["tree", "details"])
@pytest.mark.parametrize("inside", ["", "nested"])
def test_local_refresh_discards_deleted_icon_rows(peare_gui_path, tmp_path, view, inside):
    root = Path(__file__).resolve().parents[1]
    original = root / "tests/formats/pe/fixtures/MerelliBattleShip.exe"
    before = hashlib.sha256(original.read_bytes()).digest()
    inputs = tmp_path / "inputs"
    inputs.mkdir()
    destination = inputs / inside if inside else inputs
    destination.mkdir(exist_ok=True)
    for index in range(32):
        shutil.copyfile(original, destination / f"program-{index}.exe")
    scenario = tmp_path / "refresh.json"
    scenario.write_text(json.dumps({"operation": "local_icon_refresh", "view": view, "inside": inside}), encoding="utf-8")
    report = tmp_path / "report.json"
    result = subprocess.run([
        str(peare_gui_path), "--gui-test-selection", str(inputs), str(scenario), str(report),
        str(tmp_path / "refresh.png")], env=_qt_environment(root, peare_gui_path), cwd=tmp_path,
        capture_output=True, text=True, timeout=60, check=False)
    assert result.returncode == 0, result.stdout + result.stderr
    state = json.loads(report.read_text(encoding="utf-8"))
    assert state["queue_valid"] and state["pending_before"] > 0 and state["pending_after"] > 0
    assert all(hashlib.sha256(path.read_bytes()).digest() == before for path in destination.glob("*.exe"))
    assert hashlib.sha256(original.read_bytes()).digest() == before
