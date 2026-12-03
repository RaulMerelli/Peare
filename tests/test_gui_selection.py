import hashlib
import html
import json
import os
import subprocess
import shutil
import sys
import zipfile
from collections import Counter
from pathlib import Path

import pytest

from test_callback_source_abi import CallbackSource
from test_gui_archive_test import _directory_junction, _qt_environment
from test_writer import _seven_zip_executable
from external_tools import tar_executable

ROOT = Path(__file__).resolve().parent.parent
ARCHIVE = ROOT / "tests/formats/7z/fixtures/explicit-directories.7z"
EXPECTED = json.loads((ROOT / "tests/formats/7z/expected/explicit-directories.json").read_text())
HASHES = {entry["path"]: entry["sha256"] for entry in EXPECTED["tree"] if entry["sha256"]}


def run_selection(executable, tmp_path, scenario, source=ARCHIVE, settings_path=None, password=None):
    scenario_path = tmp_path / "selection.json"
    report_path = tmp_path / "selection-report.json"
    scenario_path.write_text(json.dumps(scenario), encoding="utf-8")
    environment = _qt_environment(ROOT, executable)
    environment.pop("PEARE_GUI_TEST_PASSWORD", None)
    if password is not None:
        environment["PEARE_GUI_TEST_PASSWORD"] = password
    if settings_path is not None:
        environment["PEARE_GUI_SETTINGS_FILE"] = str(settings_path)
    result = subprocess.run(
        [str(executable), "--gui-test-selection", str(source), str(scenario_path),
         str(report_path), str(tmp_path / "selection.png")],
        capture_output=True, text=True, env=environment,
        timeout=90, check=False,
    )
    assert result.returncode == 0, result.stdout + result.stderr
    report = json.loads(report_path.read_text(encoding="utf-8"))
    if "extracted" in report:
        assert report["uses_worker"] and report["interactive_priority"]
        if report["extracted"]:
            assert report["gui_heartbeats"] > 0
    return report


@pytest.mark.parametrize("view", ["tree", "details"])
@pytest.mark.parametrize("phase", ["source-open", "writer-probe"])
@pytest.mark.parametrize("action", ["", "cancel", "switch", "mode"])
def test_source_open_worker_lifecycle(peare_gui_path, tmp_path, view, phase, action):
    replacement = tmp_path / "replacement"
    replacement.mkdir()
    (replacement / "replacement.txt").write_text("replacement source remains selected", encoding="utf-8")
    before = hashlib.sha256(ARCHIVE.read_bytes()).digest()
    report = run_selection(peare_gui_path, tmp_path, {
        "operation": "source_loading", "phase": phase, "action": action, "view": view,
        "replacement": str(replacement), "cycles": 2, "retry": action in {"cancel", "mode"},
    })
    assert not report["modal"] and report["password_dialogs"] == 0
    for cycle in report["cycles"]:
        assert cycle["acted"] and cycle["used_worker"] and cycle["gate_controlled"]
        assert cycle["interactive_priority"]
        assert cycle["loading_status"] and cycle["gui_heartbeats"] >= 3
        assert cycle["before_action"]["open"] == (phase == "writer-probe")
        assert not cycle["before_action"]["can_add"]
        assert cycle["stable_after_workers"]
        assert cycle["live_workers"] == cycle["progress_dialogs"] == 0
        after = cycle["after"]
        if action in {"cancel", "mode"}:
            assert not after["open"] and not after["can_add"] and not after["capabilities"]
            assert after["error"] and after["summary"].startswith("Stopped")
            assert after["error_panels"] == 1 and after["names"] == []
            recovered = cycle["retry"]
            assert recovered["open"] and recovered["can_add"] and recovered["capabilities"]
            assert not recovered["error"] and recovered["names"] == ["empty", "nested", "root-readme.txt"]
        elif action == "switch":
            assert Path(after["source"]) == replacement and after["local"]
            assert after["names"] == ["replacement.txt"] and not after["error"]
            assert not after["can_add"] and not after["capabilities"]
        else:
            assert after["open"] and after["can_add"] and after["capabilities"]
            assert after["names"] == ["empty", "nested", "root-readme.txt"] and not after["error"]
    assert hashlib.sha256(ARCHIVE.read_bytes()).digest() == before
    assert (replacement / "replacement.txt").read_text(encoding="utf-8") == "replacement source remains selected"


@pytest.mark.parametrize("retry", [False, True])
def test_source_open_worker_password_failure_and_retry(peare_gui_path, tmp_path, retry):
    tool = _seven_zip_executable()
    if not tool:
        pytest.skip("7-Zip is required for independent encrypted source samples")
    inputs = tmp_path / "inputs"
    inputs.mkdir()
    (inputs / "secret.txt").write_text("independent encrypted input", encoding="utf-8")
    source = tmp_path / "encrypted.7z"
    password = "Source-worker-test-password"
    result = subprocess.run([tool, "a", "-t7z", "-mhe=on", "-p" + password, str(source), "."], cwd=inputs,
                            capture_output=True, text=True, timeout=30, check=False)
    assert result.returncode == 0, result.stdout + result.stderr
    before = hashlib.sha256(source.read_bytes()).digest()
    report = run_selection(peare_gui_path, tmp_path, {
        "operation": "source_loading", "password_answers": [password] if retry else [],
    }, source, password="incorrect-test-password")
    assert report["password_dialogs"] == 1 and not report["modal"]
    cycle = report["cycles"][0]
    assert cycle["acted"] and cycle["used_worker"] and cycle["stable_after_workers"]
    assert cycle["interactive_priority"]
    assert cycle["live_workers"] == cycle["progress_dialogs"] == 0
    assert cycle["after"]["open"] == retry and cycle["after"]["can_add"] == retry
    assert cycle["after"]["names"] == (["secret.txt"] if retry else [])
    assert password not in json.dumps(report)
    assert hashlib.sha256(source.read_bytes()).digest() == before


@pytest.mark.parametrize("view", ["tree", "details"])
@pytest.mark.parametrize("members", [1, 2])
@pytest.mark.parametrize("kind", ["text", "image", "font"])
@pytest.mark.parametrize("format_name", ["7z", "zip", "tar"])
def test_archive_open_does_not_probe_file_payloads(peare_gui_path, tmp_path, view, members, kind, format_name):
    tool = _seven_zip_executable()
    if not tool:
        pytest.skip("7-Zip is required for independent metadata-only open samples")
    inputs = tmp_path / "inputs"
    inputs.mkdir()
    if kind == "text":
        target = inputs / "payload.txt"
        target.write_text("metadata-only open; explicit preview payload", encoding="utf-8")
    else:
        original = ROOT / ("resources/peare.png" if kind == "image" else "tests/abi_fonts/fixtures/4x6.ttf")
        target = inputs / original.name
        shutil.copy2(original, target)
    if members == 2:
        (inputs / "sentinel.txt").write_text("second member", encoding="utf-8")
    archive = tmp_path / ("independent." + format_name)
    result = subprocess.run([tool, "a", "-t" + format_name, str(archive), "."], cwd=inputs,
                            capture_output=True, text=True, timeout=30, check=False)
    assert result.returncode == 0, result.stdout + result.stderr
    original_hash = hashlib.sha256(archive.read_bytes()).digest()
    payload_hash = hashlib.sha256(target.read_bytes()).digest()
    report = run_selection(peare_gui_path, tmp_path, {
        "operation": "metadata_open", "view": view, "path": target.name, "preview": True,
    }, archive)
    assert report["open_payload_requests"] == 0, report
    assert report["selection_payload_requests"] == 0, report
    assert report["selection_deferred"] and report["preview_enabled"]
    assert report["preview_payload_requests"] > 0
    assert not report["automatic_font_preview"] and not report["source_error"]
    if kind == "text":
        assert target.read_text(encoding="utf-8") in report["preview_text"]
    elif kind == "image":
        assert report["preview_images"] == 1
    else:
        assert report["font_preview"]
    assert hashlib.sha256(archive.read_bytes()).digest() == original_hash
    assert hashlib.sha256(target.read_bytes()).digest() == payload_hash


@pytest.mark.parametrize("view", ["tree", "details"])
def test_single_large_file_open_and_selection_do_not_fetch_payload(peare_gui_path, tmp_path, view):
    tool = _seven_zip_executable()
    if not tool:
        pytest.skip("7-Zip is required for the independent large-entry sample")
    inputs = tmp_path / "inputs"
    inputs.mkdir()
    target = inputs / "large.txt"
    target.write_bytes(b"plain test payload\n" * (1024 * 1024))
    assert target.stat().st_size > 16 * 1024 * 1024
    archive = tmp_path / "independent.7z"
    result = subprocess.run([tool, "a", "-t7z", "-mx=1", str(archive), target.name], cwd=inputs,
                            capture_output=True, text=True, timeout=30, check=False)
    assert result.returncode == 0, result.stdout + result.stderr
    original_hash = hashlib.sha256(archive.read_bytes()).digest()
    report = run_selection(peare_gui_path, tmp_path, {
        "operation": "metadata_open", "view": view, "path": target.name, "preview": True,
    }, archive)
    assert report["open_payload_requests"] == report["selection_payload_requests"] == 0
    assert report["preview_payload_requests"] == 0 and not report["preview_enabled"]
    assert "16 MiB" in report["preview_text"]
    assert not report["automatic_font_preview"] and not report["source_error"]
    assert hashlib.sha256(archive.read_bytes()).digest() == original_hash


def test_native_font_resource_selection_still_previews(peare_gui_path, tmp_path):
    source = ROOT / "tests/abi_fonts/fixtures/spleen-5x8.fon"
    original_hash = hashlib.sha256(source.read_bytes()).digest()
    report = run_selection(peare_gui_path, tmp_path, {
        "operation": "metadata_open", "path": ".rsrc/RT_FONT/#80",
    }, source)
    assert report["entry_type"] == "RT_FONT" and report["selection_font_preview"]
    assert report["selection_payload_requests"] > 0 and not report["selection_deferred"]
    assert not report["source_error"]
    assert hashlib.sha256(source.read_bytes()).digest() == original_hash


@pytest.mark.parametrize("view", ["tree", "details"])
@pytest.mark.parametrize("scale", ["1", "1.5"])
@pytest.mark.parametrize("case", ["archive-file", "archive-multiple", "archive-folder", "archive-empty-folder",
                                   "local-file", "local-multiple", "local-same-type", "nested"])
def test_selection_summary_has_one_heading(peare_gui_path, tmp_path, monkeypatch, request, view, scale, case):
    monkeypatch.setenv("QT_SCALE_FACTOR", scale)
    source = ARCHIVE
    paths = ["root-readme.txt"]
    if case == "archive-multiple":
        paths.append("nested")
    elif case == "archive-folder":
        paths = ["nested"]
    elif case == "archive-empty-folder":
        tool = _seven_zip_executable()
        if not tool:
            pytest.skip("7-Zip is required for the independent empty-folder sample")
        inputs = tmp_path / "inputs"
        (inputs / "only").mkdir(parents=True)
        source = tmp_path / "folder.7z"
        result = subprocess.run([tool, "a", "-t7z", str(source), "only"], cwd=inputs,
                                capture_output=True, text=True, timeout=30, check=False)
        assert result.returncode == 0, result.stdout + result.stderr
        paths = ["only"]
    elif case.startswith("local-"):
        source = tmp_path / "source"
        source.mkdir()
        (source / "root-readme.txt").write_text("metadata only", encoding="ascii")
        if case == "local-multiple":
            (source / "nested").mkdir()
            paths.append("nested")
        elif case == "local-same-type":
            (source / "second.txt").write_text("second selection", encoding="ascii")
            paths.append("second.txt")
    elif case == "nested":
        source = request.getfixturevalue("independent_listing_archives")[1]
        paths = ["inner.7z"]
    inputs = [source] if source.is_file() else [path for path in source.rglob("*") if path.is_file()]
    before = {path: hashlib.sha256(path.read_bytes()).digest() for path in inputs}
    report = run_selection(peare_gui_path, tmp_path, {
        "operation": "selection_summary", "view": view, "paths": paths, "width": 900, "height": 600,
    }, source)
    assert report["selection_count"] == len(paths)
    assert report["payload_requests"] == report["preview_renderers"] == 0
    assert not report["modal"] and report["details"]
    assert report["heading"] not in html.unescape(report["details"])
    if len(paths) > 1:
        assert report["heading"] == "2 items selected"
        if "nested" in paths:
            assert "Folder: 1" in report["details"]
        for kind, count in Counter(report["selected_types"]).items():
            assert html.escape(kind, quote=False) + f": {count}" in report["details"]
        assert not report["preview_enabled"]
    elif case not in {"archive-folder", "archive-empty-folder"}:
        assert "Size:" in report["details"]
        assert paths[0] in report["heading"] and paths[0] not in report["details"]
        assert report["deferred"]
        assert report["preview_enabled"] == (case != "nested")
        assert "Data address" not in report["details"] and "Code page" not in report["details"]
    else:
        assert "Type: Folder" in report["details"] and not report["preview_enabled"]
        assert "Data address" not in report["details"] and "Code page" not in report["details"]
    assert before == {path: hashlib.sha256(path.read_bytes()).digest() for path in inputs}


@pytest.mark.parametrize("case", ["first-read", "later-read", "empty-invalidated", "empty", "complete", "pre-commit"])
@pytest.mark.parametrize("existing", [False, True])
def test_resource_write_io_failures_preserve_destination(peare_gui_path, tmp_path, case, existing):
    tool = tar_executable()
    if not tool:
        pytest.skip("An independent tar writer is required")
    inputs = tmp_path / "inputs"
    inputs.mkdir()
    payload = b"independent export input\n" * (128 * 1024)
    (inputs / "payload.txt").write_bytes(payload)
    (inputs / "empty.txt").touch()
    archive = tmp_path / "independent.tar"
    result = subprocess.run([tool, "-cf", str(archive), "-C", str(inputs), "payload.txt", "empty.txt"],
                            capture_output=True, text=True, timeout=30, check=False)
    assert result.returncode == 0, result.stdout + result.stderr
    source_hash = hashlib.sha256(archive.read_bytes()).digest()
    destination = tmp_path / "output.txt"
    previous = b"previous destination must survive a failed write"
    if existing:
        destination.write_bytes(previous)
    report = run_selection(peare_gui_path, tmp_path, {
        "operation": "callback_write", "resource": "empty.txt" if case.startswith("empty") else "payload.txt",
        "destination": str(destination), "invalidate_first": case == "empty-invalidated",
        "reject_commit": case == "pre-commit",
        "fail_after": 0 if case in {"first-read", "empty-invalidated"} else
                      1024 * 1024 if case == "later-read" else -1,
    }, archive)
    success = case in {"empty", "complete"}
    assert report["written"] == success
    assert bool(report["error"]) != success
    assert report["fault_triggered"] == (case in {"first-read", "later-read", "empty-invalidated"})
    if case == "pre-commit":
        assert report["delivered"] == len(payload) and report["error"] == "Source validation failed"
    if case == "later-read":
        assert report["delivered"] == 1024 * 1024
    if success:
        assert destination.read_bytes() == (b"" if case == "empty" else payload)
    elif existing:
        assert destination.read_bytes() == previous
    else:
        assert not destination.exists()
    assert set(path.name for path in tmp_path.iterdir()) == {
        "inputs", "independent.tar", "selection.json", "selection-report.json",
    } | ({"output.txt"} if existing or success else set())
    assert hashlib.sha256(archive.read_bytes()).digest() == source_hash


@pytest.mark.parametrize("view", ["tree", "details"])
@pytest.mark.parametrize("root", [False, True])
@pytest.mark.parametrize("change", ["missing", "file", "none"])
def test_local_listing_failure_and_recovery(peare_gui_path, tmp_path, view, root, change):
    source = tmp_path / "source"
    target = source if root else source / "folder"
    target.mkdir(parents=True)
    (target / "visible.txt").write_text("unchanged local contents", encoding="utf-8")
    (target / ".hidden.txt").write_text("hidden local contents", encoding="utf-8")
    (target / "caf\u00e9-\u6771.txt").write_text("Unicode file name", encoding="utf-8")
    (target / "empty").mkdir()
    before = {path.relative_to(source): hashlib.sha256(path.read_bytes()).digest()
              for path in source.rglob("*") if path.is_file()}
    report = run_selection(peare_gui_path, tmp_path, {
        "operation": "local_listing_error", "view": view,
        "directory": "" if root else "folder", "change": change,
    }, source)
    assert report["directory_type_preserved"] and not report["modal"]
    if change != "none":
        assert report["summary"].startswith("Unavailable")
        assert report["summary_error"] and report["summary_error"] == report["preview_error"]
        assert report["retry_visible"]
        assert not report["can_create"]
        if not root:
            assert report["pending"]
    else:
        assert not report["summary_error"] and not report["preview_error"]
        assert not report["retry_visible"]
    assert set(report["recovered_names"]) == {".hidden.txt", "visible.txt", "caf\u00e9-\u6771.txt", "empty"}
    assert not report["recovered_error"] and "Unavailable" not in report["recovered_summary"]
    assert report["recovered_can_create"]
    assert before == {path.relative_to(source): hashlib.sha256(path.read_bytes()).digest()
                      for path in source.rglob("*") if path.is_file()}
    assert not (target.parent / (target.name + ".peare-moved")).exists()


@pytest.mark.parametrize("view", ["tree", "details"])
def test_local_empty_folder_is_available(peare_gui_path, tmp_path, view):
    source = tmp_path / "empty"
    source.mkdir()
    report = run_selection(peare_gui_path, tmp_path, {
        "operation": "local_listing_error", "view": view, "change": "none",
    }, source)
    assert report["summary"] == report["recovered_summary"] == "0 items"
    assert not report["summary_error"] and not report["preview_error"]
    assert not report["recovered_error"] and report["recovered_names"] == []
    assert report["can_create"] and report["recovered_can_create"]


@pytest.mark.parametrize("view", ["tree", "details"])
@pytest.mark.parametrize("kind", ["local", "archive", "encrypted"])
@pytest.mark.parametrize("nested", [False, True])
def test_refresh_preserves_browser_context(peare_gui_path, tmp_path, view, kind, nested):
    source = ARCHIVE
    password = None
    if kind != "archive":
        source = tmp_path / "source"
        (source / "nested/deep").mkdir(parents=True)
        (source / "root-readme.txt").write_text("root payload", encoding="ascii")
        (source / "nested/settings.ini").write_text("nested payload", encoding="ascii")
        for index in range(60):
            (source / f"entry-{index:03}.txt").write_text("scroll entry", encoding="ascii")
            (source / "nested" / f"entry-{index:03}.txt").write_text("scroll entry", encoding="ascii")
        if kind == "encrypted":
            tool = _seven_zip_executable()
            if not tool:
                pytest.skip("7-Zip is required for an independent encrypted refresh sample")
            archive = tmp_path / "source.7z"
            password = "Refresh-test-password"
            result = subprocess.run([tool, "a", "-t7z", "-mhe=on", "-p" + password, str(archive), "."],
                                    cwd=source, capture_output=True, text=True, timeout=60, check=False)
            assert result.returncode == 0, result.stdout + result.stderr
            source = archive
    inputs = [source] if source.is_file() else [path for path in source.rglob("*") if path.is_file()]
    before = {path: hashlib.sha256(path.read_bytes()).digest() for path in inputs}
    scenario = {"operation": "refresh", "view": view, "filter": "e",
                "paths": ["nested/settings.ini", "nested/deep"] if nested else ["root-readme.txt", "nested"]}
    if kind == "local":
        scenario["add_file"] = "entry-new.txt"
    report = run_selection(peare_gui_path, tmp_path, scenario, source, password=password)
    assert len(report["before"]["selected_paths"]) == len(scenario["paths"])
    assert report["before"] == report["after"]
    assert report["blocked_during_extraction"] and report["added_visible"]
    assert report["shortcut"] == "F5" and report["preview_renderers"] == 0
    assert not report["summary_error"]
    if view == "details":
        assert report["before"]["back_count"] > 0 and report["before"]["forward_count"] > 0
    if kind != "archive":
        assert report["before"]["vertical_scroll"] > 0
    if kind == "local":
        assert 0 < report["largest_tree_batch"] <= 128
        assert report["tree_root_insert_batches"] > 0
    if view == "details":
        assert report["details_insert_batches"] > 0
        if kind == "local":
            assert 0 < report["largest_details_batch"] <= 128
    assert before == {path: hashlib.sha256(path.read_bytes()).digest() for path in inputs}


@pytest.mark.parametrize("view", ["tree", "details"])
@pytest.mark.parametrize("action,phase", [("", ""), ("cancel", "worker"), ("cancel", "publish"),
                                          ("switch", "worker"), ("switch", "publish"), ("mode", "publish")])
def test_local_loading_worker_and_cancellation(peare_gui_path, tmp_path, view, action, phase):
    source = tmp_path / "source"
    source.mkdir()
    for index in range(1536):
        (source / f"entry-{index:04}.txt").write_text("unchanged local payload\n", encoding="ascii")
    destination = tmp_path / "destination"
    destination.mkdir()
    (destination / "latest.txt").write_text("new source payload\n", encoding="ascii")
    before = {path: hashlib.sha256(path.read_bytes()).digest() for path in source.iterdir()}
    report = run_selection(peare_gui_path, tmp_path, {
        "operation": "local_loading", "view": view, "action": action, "phase": phase,
        "destination": str(destination), "retry": action in {"cancel", "mode"}, "cycles": 3, "defer_icons": True,
    }, source)
    assert report["used_worker"] and report["loading_status"] and report["gui_heartbeats"] > 0
    assert report["acted"] == bool(action)
    assert not report["local_loop_active"] and report["live_workers"] == report["progress_dialogs"] == 0
    assert report["stable_after_workers"]
    assert report["icons_deferred"] == bool(action) and not report["icons_still_pending"]
    assert report["largest_batch"] <= 128
    if not action:
        assert len(report["names"]) == 1536
        assert report["insert_batches"] > 1 and report["largest_batch"] > 1
        assert not report["summary_error"]
        assert report["details_count"] == 1536
    elif action == "switch":
        assert report["switched"] and Path(report["source"]) == destination
        assert report["names"] == ["latest.txt"] and report["details_count"] == 1
        assert not report["summary_error"]
    else:
        assert report["summary"].startswith("Stopped") and report["summary_error"]
        assert len(report["names"]) < 1536
        assert report["recovered_count"] == 1536 and not report["recovered_error"]
    assert before == {path: hashlib.sha256(path.read_bytes()).digest() for path in source.iterdir()}


@pytest.mark.parametrize("action", ["", "cancel", "switch"])
def test_preloaded_local_details_publication(peare_gui_path, tmp_path, action):
    source = tmp_path / "source"
    child = source / "folder"
    child.mkdir(parents=True)
    entry_count = 8192
    for index in range(entry_count):
        (child / f"entry-{index:04}.txt").write_text("unchanged payload\n", encoding="ascii")
    destination = tmp_path / "destination"
    destination.mkdir()
    (destination / "latest.txt").write_text("latest source\n", encoding="ascii")
    report = run_selection(peare_gui_path, tmp_path, {
        "operation": "local_loading", "view": "tree", "preload_directory": "folder",
        "action": action, "phase": "publish", "destination": str(destination), "retry": action == "cancel",
    }, source)
    assert report["acted"] == bool(action) and report["gui_heartbeats"] > 0
    assert report["live_workers"] == report["progress_dialogs"] == 0 and not report["local_loop_active"]
    assert report["stable_after_workers"]
    if action == "cancel":
        assert report["summary"].startswith("Stopped") and "items shown" in report["summary"]
        assert 0 < report["details_count"] < entry_count
        assert report["recovered_details_count"] == entry_count and not report["recovered_error"]
    elif action == "switch":
        assert report["switched"] and report["names"] == ["latest.txt"] and report["details_count"] == 1
    else:
        assert report["details_count"] == entry_count and not report["summary_error"]


@pytest.fixture(scope="module")
def independent_listing_archives(tmp_path_factory):
    tool = _seven_zip_executable()
    if not tool:
        pytest.skip("7-Zip is required to create an independent listing sample")
    output = tmp_path_factory.mktemp("independent-listing-archives")
    inputs = output / "inputs"
    (inputs / "nested").mkdir(parents=True)
    for index in range(768):
        (inputs / f"entry-{index:04}.txt").write_text("GUI listing payload\n", encoding="ascii")
    archive = output / "inner.7z"
    result = subprocess.run([tool, "a", "-t7z", "-mx=1", str(archive), "."], cwd=inputs,
                            capture_output=True, text=True, timeout=60, check=False)
    assert result.returncode == 0, result.stdout + result.stderr
    (output / "sentinel.txt").write_text("Outer archive payload\n", encoding="ascii")
    outer = output / "outer.7z"
    result = subprocess.run([tool, "a", "-t7z", "-mx=1", str(outer), "inner.7z", "sentinel.txt"], cwd=output,
                            capture_output=True, text=True, timeout=60, check=False)
    assert result.returncode == 0, result.stdout + result.stderr
    shell = output / "shell.7z"
    result = subprocess.run([tool, "a", "-t7z", "-mx=1", str(shell), "outer.7z", "sentinel.txt"], cwd=output,
                            capture_output=True, text=True, timeout=60, check=False)
    assert result.returncode == 0, result.stdout + result.stderr
    return archive, outer, shell


@pytest.mark.parametrize("view", ["tree", "details"])
@pytest.mark.parametrize("deep", [False, True])
@pytest.mark.parametrize("action", ["", "cancel", "switch", "mode"])
def test_nested_open_worker_lifecycle(peare_gui_path, tmp_path, independent_listing_archives, view, deep, action):
    source = independent_listing_archives[2 if deep else 1]
    inside = "outer.7z/inner.7z" if deep else "inner.7z"
    destination = tmp_path / "destination"
    destination.mkdir()
    (destination / "latest.txt").write_text("replacement source", encoding="ascii")
    before = hashlib.sha256(source.read_bytes()).digest()
    report = run_selection(peare_gui_path, tmp_path, {
        "operation": "source_loading", "phase": "nested-open", "inside": inside,
        "action": action, "view": view, "replacement": str(destination), "cycles": 2,
        "retry": action in {"cancel", "mode"},
        "preview_path": inside + "/entry-0000.txt" if not action else "",
    }, source)
    expected = sorted([f"entry-{index:04}.txt" for index in range(768)] + ["nested"])
    assert not report["modal"] and report["password_dialogs"] == 0
    for cycle in report["cycles"]:
        assert cycle["acted"] and cycle["used_worker"] and cycle["gate_controlled"]
        assert cycle["interactive_priority"]
        assert cycle["loading_status"] and cycle["gui_heartbeats"] >= 3
        assert cycle["before_action"]["open"] and not cycle["before_action"]["scope_open"]
        assert cycle["stable_after_workers"]
        assert cycle["live_workers"] == cycle["progress_dialogs"] == 0
        after = cycle["after"]
        if action in {"cancel", "mode"}:
            assert after["open"] and after["capabilities"] == cycle["before_action"]["capabilities"]
            assert after["scope_pending"] and not after["scope_open"] and after["scope_error"]
            assert after["scope_names"] == [] and after["error_panels"] == 1
            recovered = cycle["retry"]
            assert recovered["scope_open"] and not recovered["scope_pending"] and not recovered["scope_error"]
            assert recovered["scope_names"] == expected
        elif action == "switch":
            assert Path(after["source"]) == destination and after["local"]
            assert after["names"] == ["latest.txt"] and not after["error"]
        else:
            assert after["scope_open"] and not after["scope_pending"] and not after["scope_error"]
            assert after["scope_names"] == expected
            assert cycle["preview_deferred"] and cycle["preview_text"].strip() == "GUI listing payload"
    assert hashlib.sha256(source.read_bytes()).digest() == before


@pytest.mark.parametrize("view", ["tree", "details"])
@pytest.mark.parametrize("deep", [False, True])
def test_nested_open_rejects_source_change_before_publication(peare_gui_path, tmp_path, independent_listing_archives, view, deep):
    original = independent_listing_archives[2 if deep else 1]
    source = tmp_path / original.name
    shutil.copy2(original, source)
    before = hashlib.sha256(original.read_bytes()).digest()
    report = run_selection(peare_gui_path, tmp_path, {
        "operation": "source_loading", "phase": "nested-open", "action": "change", "view": view,
        "inside": "outer.7z/inner.7z" if deep else "inner.7z", "retry": True,
    }, source)
    cycle = report["cycles"][0]
    assert cycle["acted"] and cycle["used_worker"] and cycle["metadata_changed"]
    assert cycle["interactive_priority"]
    assert cycle["stable_after_workers"] and cycle["live_workers"] == cycle["progress_dialogs"] == 0
    after = cycle["after"]
    assert after["scope_pending"] and not after["scope_open"] and after["scope_names"] == []
    assert "source changed" in after["scope_error"] and after["error_panels"] == 1
    assert cycle["retry"]["scope_open"] and not cycle["retry"]["scope_error"]
    assert hashlib.sha256(original.read_bytes()).digest() == hashlib.sha256(source.read_bytes()).digest() == before


@pytest.mark.parametrize("view", ["tree", "details"])
@pytest.mark.parametrize("retry", [False, True])
def test_nested_open_keeps_distinct_parent_and_child_credentials(peare_gui_path, tmp_path, view, retry):
    tool = _seven_zip_executable()
    if not tool:
        pytest.skip("7-Zip is required for independent encrypted nested samples")
    inputs = tmp_path / "inputs"
    inputs.mkdir()
    (inputs / "secret.txt").write_text("nested encrypted payload", encoding="utf-8")
    parent_password = "Outer-test-password"
    child_password = "Inner-test-password"
    inner = tmp_path / "inner.7z"
    result = subprocess.run([tool, "a", "-t7z", "-mhe=on", "-p" + child_password, str(inner), "."], cwd=inputs,
                            capture_output=True, text=True, timeout=30, check=False)
    assert result.returncode == 0, result.stdout + result.stderr
    source = tmp_path / "outer.7z"
    result = subprocess.run([tool, "a", "-t7z", "-mhe=on", "-p" + parent_password, str(source), inner.name], cwd=tmp_path,
                            capture_output=True, text=True, timeout=30, check=False)
    assert result.returncode == 0, result.stdout + result.stderr
    before = hashlib.sha256(source.read_bytes()).digest()
    report = run_selection(peare_gui_path, tmp_path, {
        "operation": "source_loading", "phase": "nested-open", "inside": "inner.7z", "view": view,
        "password_answers": [child_password] if retry else [],
        "preview_path": "inner.7z/secret.txt" if retry else "",
    }, source, password=parent_password)
    cycle = report["cycles"][0]
    assert report["password_dialogs"] == 1 and not report["modal"]
    assert cycle["acted"] and cycle["used_worker"] and cycle["stable_after_workers"]
    assert cycle["interactive_priority"]
    assert cycle["live_workers"] == cycle["progress_dialogs"] == 0
    assert cycle["after"]["open"] and cycle["after"]["scope_open"] == retry
    if retry:
        assert cycle["after"]["scope_names"] == ["secret.txt"] and not cycle["after"]["scope_error"]
        assert cycle["preview_deferred"] and cycle["preview_text"] == "nested encrypted payload"
    else:
        assert cycle["after"]["scope_pending"] and cycle["after"]["scope_error"]
        assert cycle["after"]["scope_names"] == [] and cycle["after"]["error_panels"] == 1
    assert parent_password not in json.dumps(report) and child_password not in json.dumps(report)
    assert hashlib.sha256(source.read_bytes()).digest() == before


@pytest.mark.parametrize("nested", [False, True])
@pytest.mark.parametrize("phase", ["tree", "details"])
@pytest.mark.parametrize("action", ["", "cancel", "switch", "mode"])
def test_archive_listing_slices_and_stale_results(peare_gui_path, tmp_path, independent_listing_archives,
                                                  nested, phase, action):
    archive = independent_listing_archives[1 if nested else 0]
    before = hashlib.sha256(archive.read_bytes()).digest()
    destination = tmp_path / "destination"
    destination.mkdir()
    (destination / "latest.txt").write_text("Latest source\n", encoding="ascii")
    report = run_selection(peare_gui_path, tmp_path, {
        "operation": "archive_loading", "view": "details", "action": action, "phase": phase,
        "inside": "inner.7z" if nested else "", "destination": str(destination),
        "retry": action in {"cancel", "mode"}, "cycles": 2, "defer_icons": True,
    }, archive)
    assert report["acted"] == bool(action) and report["gui_heartbeats"] > 0 and report["loading_status"]
    assert report["live_workers"] == report["progress_dialogs"] == 0 and not report["local_loop_active"]
    assert report["stable_after_workers"] and not report["icons_still_pending"]
    assert 1 < report["largest_batch"] <= 128
    expected_names = {"nested"} | {f"entry-{index:04}.txt" for index in range(768)}
    assert len(report["scope_names"]) == len(set(report["scope_names"]))
    if action == "switch":
        assert report["switched"] and report["names"] == ["latest.txt"] and report["details_count"] == 1
        assert not report["summary_error"]
    elif action:
        assert report["summary"].startswith("Stopped") and report["summary_error"]
        assert report["error_panels"] == 1
        assert set(report["scope_names"]) <= expected_names
        assert report["details_count"] < 769
        if phase == "tree":
            assert report["scope_count"] < 769
        assert report["recovered_details_count"] == 769 and not report["recovered_error"]
        assert set(report["recovered_scope_names"]) == expected_names
    else:
        assert report["details_count"] == report["scope_count"] == 769 and not report["summary_error"]
        assert set(report["scope_names"]) == expected_names
    assert hashlib.sha256(archive.read_bytes()).digest() == before


@pytest.mark.parametrize("nested", [False, True])
@pytest.mark.parametrize("phase", ["tree", "details"])
def test_cancel_refresh_does_not_start_more_listing_jobs(peare_gui_path, tmp_path,
                                                        independent_listing_archives, nested, phase):
    archive = independent_listing_archives[1 if nested else 0]
    report = run_selection(peare_gui_path, tmp_path, {
        "operation": "archive_loading", "view": "details", "action": "cancel", "phase": phase,
        "inside": "inner.7z" if nested else "", "refreshing": True, "after_rows": 256, "retry": True,
    }, archive)
    assert report["acted"] and report["summary"].startswith("Stopped") and report["summary_error"]
    assert report["tasks_after_action"] == 0
    assert report["recovered_details_count"] == 769 and not report["recovered_error"]


def test_complete_resource_export_after_cancelled_root_listing(peare_gui_path, tmp_path,
                                                              independent_listing_archives):
    archive = independent_listing_archives[0]
    original = hashlib.sha256(archive.read_bytes()).digest()
    output = tmp_path / "export"
    report = run_selection(peare_gui_path, tmp_path, {
        "operation": "archive_loading", "view": "details", "action": "cancel", "phase": "tree",
        "after_rows": 256, "export_after_stop": str(output),
    }, archive)
    assert report["acted"] and report["scope_count"] < 769 and report["summary"].startswith("Stopped")
    assert report["stable_after_workers"]
    exported = report["complete_export"]
    assert exported["uses_worker"] and exported["interactive_priority"]
    assert exported["failed"] == 0 and not exported["cancelled"]
    assert exported["extracted"] == 768
    destination = output / "inner_resources"
    assert (destination / "nested").is_dir()
    files = sorted(path for path in destination.rglob("*") if path.is_file())
    assert {path.name for path in files} == {f"entry-{index:04}.txt" for index in range(768)}
    expected_payload = (archive.parent / "inputs/entry-0000.txt").read_bytes()
    assert all(path.read_bytes() == expected_payload for path in files)
    assert hashlib.sha256(archive.read_bytes()).digest() == original


@pytest.mark.parametrize("view", ["tree", "details"])
@pytest.mark.parametrize("invalidate", [False, True])
def test_root_listing_failure_is_not_empty_success(peare_gui_path, tmp_path, view, invalidate):
    before = hashlib.sha256(ARCHIVE.read_bytes()).digest()
    report = run_selection(peare_gui_path, tmp_path, {
        "view": view, "operation": "listing_error", "invalidate": invalidate,
    })
    if invalidate:
        assert report["summary"] == "Unavailable"
        assert report["summary_error"] and "open" in report["summary_error"].lower()
        assert report["preview_error"] == report["summary_error"]
        assert report["preview_width"] >= report["viewport_width"] - 24
        assert "No item selected" not in report["message"]
        assert report["items"] == 0
    else:
        assert report["items"] > 0 and not report["summary_error"]
        assert not report["preview_error"]
    assert report["recovered_items"] > 0 and not report["recovered_error"]
    assert "Unavailable" not in report["recovered_summary"]
    assert report["wrapper_range_errors"]
    assert hashlib.sha256(ARCHIVE.read_bytes()).digest() == before


@pytest.mark.parametrize("view", ["tree", "details"])
@pytest.mark.parametrize("stage", ["folders", "folder-type", "resources", "resource-open"])
def test_listing_abi_errors_keep_partial_entries_visible(peare_gui_path, tmp_path, view, stage):
    before = hashlib.sha256(ARCHIVE.read_bytes()).digest()
    report = run_selection(peare_gui_path, tmp_path, {
        "view": view, "operation": "listing_error", "fail_stage": stage,
        "fail_at": 2 if stage == "resource-open" else 1,
    })
    assert report["fault_triggered"] and report["listing_failures"] > 0
    assert report["summary_error"] == report["preview_error"]
    assert report["preview_width"] >= report["viewport_width"] - 24
    assert report["summary_error"] and "No item selected" not in report["message"]
    if stage == "resource-open":
        assert report["listed_resources"] == 1 and report["items"] > 0
        assert report["summary"].startswith("Incomplete listing")
    else:
        assert report["listed_resources"] == 0
        assert report["summary"].startswith(("Unavailable", "Incomplete listing"))
    assert report["recovered_items"] > 0 and not report["recovered_error"]
    assert report["wrapper_range_errors"]
    assert hashlib.sha256(ARCHIVE.read_bytes()).digest() == before


@pytest.mark.parametrize("view", ["tree", "details"])
def test_real_empty_archive_is_a_successful_listing(peare_gui_path, peare_lib, tmp_path, view):
    source = ROOT / "tests/formats/7z/fixtures/empty.7z"
    before = hashlib.sha256(source.read_bytes()).digest()
    opener = peare_lib.open_file(str(source))
    assert opener is not None
    try:
        assert opener.container_format() == EXPECTED["container_format"] and opener.folder_count() == 0
    finally:
        opener.close()
    callback = CallbackSource(peare_lib, source)
    try:
        opener = peare_lib._open_source(callback.handle)
        assert opener is not None
        try:
            assert opener.folder_count() == 0
        finally:
            opener.close()
    finally:
        peare_lib._lib.peare_source_destroy(callback.handle)
    report = run_selection(peare_gui_path, tmp_path, {"view": view, "operation": "listing_error"}, source)
    assert report["summary"] == "0 items" and report["items"] == report["listed_resources"] == 0
    assert not report["summary_error"] and not report["preview_error"] and report["listing_failures"] == 0
    assert report["recovered_summary"] == "0 items" and not report["recovered_error"]
    assert report["wrapper_range_errors"]
    assert hashlib.sha256(source.read_bytes()).digest() == before


def test_unrecognized_empty_file_reports_inline_open_error(peare_gui_path, tmp_path):
    source = tmp_path / "empty.data"
    source.touch()
    report = run_selection(peare_gui_path, tmp_path, {"operation": "open_error"}, source)
    assert not report["open"] and not report["modal"]
    assert report["summary"] == "Unavailable" and "Cannot open file" in report["summary_error"]
    assert report["preview_error"] == report["summary_error"]
    assert source.stat().st_size == 0


@pytest.mark.parametrize("view", ["tree", "details"])
def test_failed_native_directory_expansion_is_not_empty_success(peare_gui_path, tmp_path, view):
    source = ROOT / "tests/formats/floppy/fixtures/FD14-Floppy.zip"
    before = hashlib.sha256(source.read_bytes()).digest()
    report = run_selection(peare_gui_path, tmp_path, {
        "view": view, "paths": ["720k/x86BOOT.img/freedos"], "operation": "enumeration_error",
        "destination": str(tmp_path / "output"),
    }, source)
    assert report["extracted"] == 0 and report["failed"] == 1
    assert report["pending"] and report["expansion_error"]
    assert report["summary"].startswith("Unavailable")
    assert report["summary_error"] == report["expansion_error"]
    assert report["preview_error"] == report["expansion_error"]
    assert report["files"][0]["status"] == "Failed"
    assert report["expansion_error"] == report["files"][0]["error"]
    assert not any(path.is_file() for path in (tmp_path / "output").rglob("*"))
    assert hashlib.sha256(source.read_bytes()).digest() == before


@pytest.mark.parametrize("view", ["tree", "details"])
def test_real_empty_directory_is_not_an_enumeration_failure(peare_gui_path, tmp_path, view):
    tool = tar_executable()
    if not tool:
        pytest.skip("An independent tar writer is required")
    inputs = tmp_path / "inputs"
    (inputs / "empty").mkdir(parents=True)
    archive = tmp_path / "empty-directory.tar"
    result = subprocess.run([tool, "-cf", str(archive), "-C", str(inputs), "empty"],
                            capture_output=True, text=True, timeout=30, check=False)
    assert result.returncode == 0, result.stdout + result.stderr
    before = hashlib.sha256(archive.read_bytes()).digest()
    destination = tmp_path / "output"
    report = run_selection(peare_gui_path, tmp_path, {
        "view": view, "paths": ["empty"], "destination": str(destination),
    }, archive)
    assert report["failed"] == 0 and report["extracted"] == 0 and not report["cancelled"]
    assert (destination / "empty").is_dir()
    assert hashlib.sha256(archive.read_bytes()).digest() == before


@pytest.mark.parametrize("view", ["tree", "details"])
@pytest.mark.parametrize("paths", [["root-readme.txt"], ["nested"], [], ["root-readme.txt", "nested"]])
def test_context_menu_uses_shared_selection_actions(peare_gui_path, tmp_path, view, paths):
    before = hashlib.sha256(ARCHIVE.read_bytes()).hexdigest()
    report = run_selection(peare_gui_path, tmp_path, {
        "view": view, "paths": paths, "operation": "context_menu",
    })
    ids = [action["id"] for action in report["actions"]]
    assert report["shared"] and "extract" in ids
    assert ids.count("extract") == 1
    assert all(action["enabled"] for action in report["actions"])
    if len(paths) > 1:
        assert "preview" not in ids and "converted" not in ids and "replace" not in ids
    elif paths == ["root-readme.txt"]:
        assert "preview" in ids
    assert hashlib.sha256(ARCHIVE.read_bytes()).hexdigest() == before


def test_context_menu_of_unopened_nested_container_stays_lazy(peare_gui_path, tmp_path):
    source = ROOT / "tests/formats/floppy/fixtures/FD14-Floppy.zip"
    before = hashlib.sha256(source.read_bytes()).hexdigest()
    report = run_selection(peare_gui_path, tmp_path, {
        "paths": ["720k/x86BOOT.img"], "operation": "context_menu",
    }, source)
    ids = [action["id"] for action in report["actions"]]
    assert "extract" in ids and "preview" not in ids and "converted" not in ids
    assert hashlib.sha256(source.read_bytes()).hexdigest() == before


def test_nested_context_cannot_redirect_creation_to_parent_archive(peare_gui_path, tmp_path):
    source = ROOT / "tests/formats/floppy/fixtures/FD14-Floppy.zip"
    before = hashlib.sha256(source.read_bytes()).hexdigest()
    report = run_selection(peare_gui_path, tmp_path, {
        "paths": ["720k/x86BOOT.img/freedos/bin/attrib.com"], "operation": "context_menu",
        "return_to": "720k/x86BOOT.img",
    }, source)
    ids = [action["id"] for action in report["actions"]]
    assert not set(ids).intersection({"add", "new_folder", "new_file", "rename", "delete", "replace"})
    assert not report["add_enabled"] and not report["new_file_enabled"] and not report["new_folder_enabled"]
    assert report["add_restored"] and report["new_file_restored"] and report["new_folder_restored"]
    assert hashlib.sha256(source.read_bytes()).hexdigest() == before


@pytest.mark.parametrize("target_writable", [True, False])
def test_drop_uses_hit_destination_not_unrelated_selection(peare_gui_path, tmp_path, target_writable):
    original = ROOT / "tests/formats/floppy/fixtures/FD14-Floppy.zip"
    source = tmp_path / "copy.zip"
    shutil.copy2(original, source)
    before = hashlib.sha256(source.read_bytes()).hexdigest()
    payload = tmp_path / "dropped.txt"
    payload.write_text("independent drop payload", encoding="ascii")
    nested = "720k/x86BOOT.img/freedos/bin/attrib.com"
    report = run_selection(peare_gui_path, tmp_path, {
        "paths": [nested], "operation": "drop_file", "drop_source": str(payload),
        "drop_target": "720k" if target_writable else nested,
        "expect_drop_failure": not target_writable,
    }, source)
    if target_writable:
        assert report["completed"]
        with zipfile.ZipFile(source) as result, zipfile.ZipFile(original) as reference:
            assert set(result.namelist()) == set(reference.namelist()) | {"720k/dropped.txt"}
            assert result.read("720k/dropped.txt") == payload.read_bytes()
            for entry in reference.namelist():
                assert hashlib.sha256(result.read(entry)).digest() == hashlib.sha256(reference.read(entry)).digest()
    else:
        assert not report["completed"] and report["error"]
        assert hashlib.sha256(source.read_bytes()).hexdigest() == before
    assert hashlib.sha256(original.read_bytes()).hexdigest() == before


def test_local_file_context_reuses_preview_without_export_commands(peare_gui_path, tmp_path):
    source = tmp_path / "folder"
    source.mkdir()
    (source / "example.txt").write_text("context payload", encoding="ascii")
    report = run_selection(peare_gui_path, tmp_path, {
        "paths": ["example.txt"], "operation": "context_menu",
    }, source)
    ids = [action["id"] for action in report["actions"]]
    assert "open" in ids and "preview" in ids
    assert "extract" not in ids and "converted" not in ids and "nested_export" not in ids
    assert (source / "example.txt").read_text(encoding="ascii") == "context payload"


@pytest.mark.parametrize("view", ["tree", "details"])
def test_extract_from_shared_context_action(peare_gui_path, tmp_path, view):
    destination = tmp_path / "extracted"
    report = run_selection(peare_gui_path, tmp_path, {
        "paths": ["root-readme.txt"], "destination": str(destination),
        "operation": "context_extract", "view": view,
    })
    assert report["extracted"] == 1 and report["failed"] == 0
    assert hashlib.sha256((destination / "root-readme.txt").read_bytes()).hexdigest() == HASHES["root-readme.txt"]


@pytest.mark.parametrize("invalid", ["empty", "file", "under-file"])
def test_invalid_extraction_destination_stays_in_dialog(peare_gui_path, tmp_path, invalid):
    existing = tmp_path / "existing-file"
    existing.write_text("keep existing", encoding="ascii")
    destination = "" if invalid == "empty" else str(existing) if invalid == "file" else str(existing / "inside")
    report = run_selection(peare_gui_path, tmp_path, {
        "paths": ["root-readme.txt"], "destination": destination, "invalid_destination": True,
    })
    assert report == {}
    assert existing.read_text(encoding="ascii") == "keep existing"


def test_relative_extraction_destination_is_relative_to_source(peare_gui_path, tmp_path):
    source = tmp_path / "copy.7z"
    shutil.copy2(ARCHIVE, source)
    report = run_selection(peare_gui_path, tmp_path, {
        "paths": ["root-readme.txt"], "destination": "relative-output",
    }, source)
    assert report["extracted"] == 1 and report["failed"] == 0
    assert Path(report["destination"]) == tmp_path / "relative-output"
    assert hashlib.sha256((tmp_path / "relative-output/root-readme.txt").read_bytes()).hexdigest() == HASHES["root-readme.txt"]


def test_direct_font_context_does_not_offer_archive_commands(peare_gui_path, tmp_path):
    source = ROOT / "tests/abi_fonts/fixtures/4x6.ttf"
    before = hashlib.sha256(source.read_bytes()).hexdigest()
    report = run_selection(peare_gui_path, tmp_path, {
        "paths": ["4x6.ttf"], "operation": "context_menu",
    }, source)
    ids = [action["id"] for action in report["actions"]]
    assert ids == ["converted"] and report["shared"]
    assert hashlib.sha256(source.read_bytes()).hexdigest() == before


def test_extraction_destination_history_is_saved_only_after_accept(peare_gui_path, tmp_path):
    settings = tmp_path / "workspace.ini"
    destination = tmp_path / "extracted"
    first = tmp_path / "first"
    first.mkdir()
    report = run_selection(peare_gui_path, first, {
        "paths": ["root-readme.txt"], "destination": str(destination),
    }, settings_path=settings)
    assert report["extracted"] == 1
    saved = settings.read_bytes()
    second = tmp_path / "second"
    second.mkdir()
    report = run_selection(peare_gui_path, second, {
        "paths": ["root-readme.txt"], "destination": str(tmp_path / "cancelled"),
        "expected_destination_history": str(destination), "cancel_dialog": True,
    }, settings_path=settings)
    assert report == {} and settings.read_bytes() == saved
    assert not (tmp_path / "cancelled").exists()


@pytest.mark.parametrize("view", ["tree", "details"])
@pytest.mark.parametrize("preserve_paths", [True, False])
def test_batch_extract_files_and_directories(peare_gui_path, tmp_path, view, preserve_paths):
    destination = tmp_path / "extracted"
    before = hashlib.sha256(ARCHIVE.read_bytes()).hexdigest()
    report = run_selection(peare_gui_path, tmp_path, {
        "view": view, "paths": ["empty", "nested", "root-readme.txt"],
        "destination": str(destination), "preserve_paths": preserve_paths,
    })
    assert report["extracted"] == 3 and report["failed"] == 0
    assert not report["cancelled"]
    for path, expected in HASHES.items():
        output = destination / (path if preserve_paths else Path(path).name)
        assert hashlib.sha256(output.read_bytes()).hexdigest() == expected
    if preserve_paths:
        assert (destination / "empty").is_dir()
    assert hashlib.sha256(ARCHIVE.read_bytes()).hexdigest() == before


def test_batch_does_not_extract_overlapping_selection_twice(peare_gui_path, tmp_path):
    destination = tmp_path / "extracted"
    report = run_selection(peare_gui_path, tmp_path, {
        "view": "tree", "paths": ["nested", "nested/settings.ini"],
        "destination": str(destination),
    })
    assert report["extracted"] == 2 and report["failed"] == 0
    assert not list(destination.rglob("*_2.*"))


def test_tree_extract_preserves_selected_files_parent_paths(peare_gui_path, tmp_path):
    destination = tmp_path / "extracted"
    report = run_selection(peare_gui_path, tmp_path, {
        "view": "tree", "paths": ["root-readme.txt", "nested/settings.ini"],
        "destination": str(destination),
    })
    assert report["extracted"] == 2 and report["failed"] == 0
    for path in ["root-readme.txt", "nested/settings.ini"]:
        assert hashlib.sha256((destination / path).read_bytes()).hexdigest() == HASHES[path]


def test_extract_without_selection_uses_current_folder(peare_gui_path, tmp_path):
    destination = tmp_path / "extracted"
    report = run_selection(peare_gui_path, tmp_path, {
        "paths": [], "destination": str(destination),
    })
    assert report["extracted"] == 3 and report["failed"] == 0
    for path, expected in HASHES.items():
        assert hashlib.sha256((destination / path).read_bytes()).hexdigest() == expected


@pytest.mark.parametrize("conflict", [0, 1, 2])
def test_extraction_conflict_policy(peare_gui_path, tmp_path, conflict):
    destination = tmp_path / "extracted"
    destination.mkdir()
    existing = destination / "root-readme.txt"
    existing.write_bytes(b"existing content")
    report = run_selection(peare_gui_path, tmp_path, {
        "paths": ["root-readme.txt"], "destination": str(destination), "conflict": conflict,
    })
    assert report["failed"] == 0
    if conflict == 1:
        assert report["skipped"] == 1 and report["extracted"] == 0
    else:
        output = destination / ("root-readme_2.txt" if conflict == 0 else "root-readme.txt")
        assert report["extracted"] == 1
        assert hashlib.sha256(output.read_bytes()).hexdigest() == HASHES["root-readme.txt"]
    if conflict != 2:
        assert existing.read_bytes() == b"existing content"


@pytest.mark.parametrize("view", ["tree", "details"])
@pytest.mark.parametrize("scale", ["1", "1.5"])
@pytest.mark.parametrize("action", ["keep", "skip", "replace", "cancel", "progress_cancel", "enter", "escape"])
def test_extraction_interactive_conflict(peare_gui_path, tmp_path, monkeypatch, view, scale, action):
    monkeypatch.setenv("QT_SCALE_FACTOR", scale)
    before = hashlib.sha256(ARCHIVE.read_bytes()).digest()
    destination = tmp_path / "extracted"
    destination.mkdir()
    existing = destination / "root-readme.txt"
    existing.write_bytes(b"existing content")
    report = run_selection(peare_gui_path, tmp_path, {
        "view": view, "paths": ["root-readme.txt"], "destination": str(destination),
        "conflict": 3, "conflict_answers": [{"action": action}], "width": 900, "height": 600,
    })
    assert report["failed"] == 0 and report["gui_heartbeats"] > 0
    assert len(report["conflict_dialogs"]) == 1
    dialog = report["conflict_dialogs"][0]
    assert dialog["on_gui_thread"] and Path(dialog["path"]) == existing
    assert f"{len(b'existing content')} bytes" in dialog["existing"] and "Modified:" in dialog["existing"]
    size = next(entry["size"] for entry in EXPECTED["tree"] if entry["path"] == "root-readme.txt")
    assert dialog["incoming"] == f"{size} bytes"
    assert report["cancelled"] == (action in {"cancel", "progress_cancel", "escape"})
    assert report["skipped"] == (action in {"skip", "enter"})
    assert report["extracted"] == (action in {"keep", "replace"})
    if action in {"keep", "replace"}:
        output = destination / ("root-readme_2.txt" if action == "keep" else "root-readme.txt")
        assert hashlib.sha256(output.read_bytes()).hexdigest() == HASHES["root-readme.txt"]
    if action != "replace":
        assert existing.read_bytes() == b"existing content"
    expected_names = {"root-readme.txt", "root-readme_2.txt"} if action == "keep" else {"root-readme.txt"}
    assert {path.name for path in destination.iterdir()} == expected_names
    assert hashlib.sha256(ARCHIVE.read_bytes()).digest() == before


@pytest.mark.parametrize("view", ["tree", "details"])
@pytest.mark.parametrize("action", ["keep", "skip", "replace", "mixed"])
def test_extraction_conflict_batch_decisions(peare_gui_path, tmp_path, view, action):
    before = hashlib.sha256(ARCHIVE.read_bytes()).digest()
    destination = tmp_path / "extracted"
    destination.mkdir()
    paths = list(HASHES)
    expected = {Path(path).name: digest for path, digest in HASHES.items()}
    for name in expected:
        (destination / name).write_bytes(b"existing content")
    answers = [{"action": choice} for choice in ["skip", "replace", "keep"]] if action == "mixed" else [
        {"action": action, "all": True}]
    report = run_selection(peare_gui_path, tmp_path, {
        "view": view, "paths": ["root-readme.txt", "nested"], "destination": str(destination), "preserve_paths": False,
        "conflict": 3, "conflict_answers": answers,
    })
    assert not report["failed"] and not report["cancelled"]
    assert len(report["conflict_dialogs"]) == len(answers)
    assert all(row["on_gui_thread"] for row in report["conflict_dialogs"])
    choices = {Path(row["path"]).name: answer["action"]
               for row, answer in zip(report["conflict_dialogs"], answers)}
    if action != "mixed":
        choices = {name: action for name in expected}
    for name, digest in expected.items():
        original = destination / name
        choice = choices[name]
        if choice != "replace":
            assert original.read_bytes() == b"existing content"
        output = original.with_name(original.stem + "_2" + original.suffix) if choice == "keep" else original
        if choice != "skip":
            assert hashlib.sha256(output.read_bytes()).hexdigest() == digest
    assert report["skipped"] == (len(paths) if action == "skip" else 1 if action == "mixed" else 0)
    assert report["extracted"] + report["skipped"] == len(paths)
    assert hashlib.sha256(ARCHIVE.read_bytes()).digest() == before


@pytest.mark.parametrize("view", ["tree", "details"])
def test_extraction_rejects_changed_conflict_destination(peare_gui_path, tmp_path, view):
    destination = tmp_path / "extracted"
    destination.mkdir()
    existing = destination / "root-readme.txt"
    existing.write_bytes(b"existing content")
    report = run_selection(peare_gui_path, tmp_path, {
        "view": view, "paths": ["root-readme.txt"], "destination": str(destination),
        "conflict": 3, "conflict_answers": [{"action": "replace", "change_existing": True}],
    })
    assert report["failed"] == 1 and report["extracted"] == 0 and not report["cancelled"]
    assert existing.read_bytes() == b"changed while deciding"
    assert "changed while awaiting" in report["files"][0]["error"]


@pytest.mark.parametrize("view", ["tree", "details"])
@pytest.mark.parametrize("action", ["cancel", "progress_cancel"])
def test_extraction_conflict_cancel_retains_completed_files(peare_gui_path, tmp_path, view, action):
    before = hashlib.sha256(ARCHIVE.read_bytes()).digest()
    destination = tmp_path / "extracted"
    destination.mkdir()
    expected = {Path(path).name: digest for path, digest in HASHES.items()}
    for name in expected:
        (destination / name).write_bytes(b"existing content")
    report = run_selection(peare_gui_path, tmp_path, {
        "view": view, "paths": ["root-readme.txt", "nested"], "destination": str(destination),
        "preserve_paths": False, "conflict": 3,
        "conflict_answers": [{"action": "replace"}, {"action": action}],
    })
    assert report["cancelled"] and report["extracted"] == 1 and report["failed"] == report["skipped"] == 0
    assert len(report["conflict_dialogs"]) == 2
    completed = Path(report["conflict_dialogs"][0]["path"]).name
    for name, digest in expected.items():
        output = destination / name
        if name == completed:
            assert hashlib.sha256(output.read_bytes()).hexdigest() == digest
        else:
            assert output.read_bytes() == b"existing content"
    assert {path.name for path in destination.iterdir()} == set(expected)
    assert hashlib.sha256(ARCHIVE.read_bytes()).digest() == before


@pytest.mark.parametrize("view", ["tree", "details"])
def test_extraction_ask_cannot_offer_to_replace_source(peare_gui_path, tmp_path, view):
    source = tmp_path / "root-readme.txt"
    shutil.copyfile(ARCHIVE, source)
    before = source.read_bytes()
    report = run_selection(peare_gui_path, tmp_path, {
        "view": view, "paths": ["root-readme.txt"], "destination": str(tmp_path), "conflict": 3,
    }, source)
    assert report["failed"] == 1 and report["extracted"] == 0
    assert report["conflict_dialogs"] == []
    assert "source archive" in report["files"][0]["error"]
    assert source.read_bytes() == before


def test_cancel_extraction_dialog_writes_nothing(peare_gui_path, tmp_path):
    destination = tmp_path / "extracted"
    report = run_selection(peare_gui_path, tmp_path, {
        "paths": ["root-readme.txt"], "destination": str(destination), "cancel_dialog": True,
    })
    assert report == {} and not destination.exists()


def test_cancel_extraction_preserves_existing_file(peare_gui_path, tmp_path):
    destination = tmp_path / "extracted"
    destination.mkdir()
    existing = destination / "root-readme.txt"
    existing.write_bytes(b"keep original")
    report = run_selection(peare_gui_path, tmp_path, {
        "paths": ["root-readme.txt"], "destination": str(destination),
        "conflict": 2, "cancel_during_write": True,
    })
    assert report["cancelled"] and report["extracted"] == 0
    assert existing.read_bytes() == b"keep original"


def test_extract_nested_disk_as_original_without_opening_it(peare_gui_path, tmp_path):
    source = ROOT / "tests/formats/floppy/fixtures/FD14-Floppy.zip"
    destination = tmp_path / "extracted"
    report = run_selection(peare_gui_path, tmp_path, {
        "paths": ["720k/x86BOOT.img"], "destination": str(destination),
    }, source)
    assert report["extracted"] == 1 and report["failed"] == 0
    with zipfile.ZipFile(source) as archive:
        expected = archive.read("720k/x86BOOT.img")
    assert (destination / "x86BOOT.img").read_bytes() == expected


@pytest.mark.parametrize("view,expanded", [("tree", False), ("details", False), ("tree", True)])
def test_worker_extracts_native_directory_without_expanding_browser(peare_gui_path, tmp_path, view, expanded):
    source = ROOT / "tests/formats/floppy/fixtures/FD14-Floppy.zip"
    entries = json.loads((ROOT / "tests/formats/floppy/expected/FD14-Floppy.json").read_text(encoding="utf-8"))["tree"]
    oracle = json.loads((ROOT / "tests/formats/floppy/oracles/7zip-19-original-file-hashes.json").read_text(encoding="utf-8"))
    prefix = "720k/x86BOOT.img/freedos/"
    expected = {entry["path"][len(prefix):]: entry["sha256"] or oracle["files"].get(entry["path"]) for entry in entries
                if entry["path"].startswith(prefix) and (entry["sha256"] or entry["path"] in oracle["files"])}
    assert expected
    before = hashlib.sha256(source.read_bytes()).digest()
    assert before.hex() == oracle["archive_sha256"]
    destination = tmp_path / "output"
    report = run_selection(peare_gui_path, tmp_path, {
        "view": view, "paths": ([prefix + "bin/attrib.com"] if expanded else []) + [prefix.rstrip("/")],
        "destination": str(destination),
    }, source)
    assert report["extracted"] == len(expected) and report["failed"] == 0
    base = destination / ("720k/x86BOOT.img/freedos" if view == "tree" else "freedos")
    for path, digest in expected.items():
        assert hashlib.sha256((base / path).read_bytes()).hexdigest() == digest
    assert len([path for path in destination.rglob("*") if path.is_file()]) == len(expected)
    assert hashlib.sha256(source.read_bytes()).digest() == before


@pytest.mark.parametrize("view", ["tree", "details"])
def test_worker_reopens_full_native_container_ancestry(peare_gui_path, tmp_path, view):
    source = ROOT / "tests/formats/floppy/fixtures/FD14-Floppy.zip"
    path = "720k/x86BOOT.img/freedos/bin/attrib.com"
    entries = json.loads((ROOT / "tests/formats/floppy/expected/FD14-Floppy.json").read_text(encoding="utf-8"))["tree"]
    expected = next(entry["sha256"] for entry in entries if entry["path"] == path)
    before = hashlib.sha256(source.read_bytes()).digest()
    destination = tmp_path / "output"
    report = run_selection(peare_gui_path, tmp_path, {
        "view": view, "paths": [path], "destination": str(destination),
    }, source)
    assert report["extracted"] == 1 and report["failed"] == 0
    assert hashlib.sha256((destination / (path if view == "tree" else "attrib.com")).read_bytes()).hexdigest() == expected
    assert hashlib.sha256(source.read_bytes()).digest() == before


def test_worker_reuses_encrypted_source_credentials(peare_gui_path, tmp_path):
    tool = _seven_zip_executable()
    if not tool:
        pytest.skip("7-Zip is required for the independent encrypted sample")
    payload = tmp_path / "secret.txt"
    payload.write_bytes(b"independent extraction worker payload\n")
    source = tmp_path / "encrypted.7z"
    password = "Extraction-worker-password"
    result = subprocess.run([tool, "a", "-t7z", "-mhe=on", "-p" + password, str(source), str(payload)],
                            capture_output=True, text=True, timeout=30, check=False)
    assert result.returncode == 0, result.stdout + result.stderr
    before = hashlib.sha256(source.read_bytes()).digest()
    destination = tmp_path / "output"
    report = run_selection(peare_gui_path, tmp_path, {
        "paths": ["secret.txt"], "destination": str(destination),
    }, source, password=password)
    assert report["extracted"] == 1 and report["failed"] == 0
    assert (destination / "secret.txt").read_bytes() == payload.read_bytes()
    assert password not in json.dumps(report)
    assert hashlib.sha256(source.read_bytes()).digest() == before


def test_worker_rejects_a_source_replaced_after_browser_open(peare_gui_path, tmp_path):
    tool = tar_executable()
    if not tool:
        pytest.skip("An independent tar writer is required")
    originals = []
    for name, payload in [("old", b"old payload"), ("new", b"new payload")]:
        inputs = tmp_path / name
        inputs.mkdir()
        (inputs / "note.txt").write_bytes(payload)
        archive = tmp_path / (name + ".tar")
        result = subprocess.run([tool, "-cf", str(archive), "-C", str(inputs), "note.txt"],
                                capture_output=True, text=True, timeout=30, check=False)
        assert result.returncode == 0, result.stdout + result.stderr
        originals.append((archive, hashlib.sha256(archive.read_bytes()).digest()))
    source = tmp_path / "disposable.tar"
    shutil.copy2(originals[0][0], source)
    os.utime(source, (1700000000, 1700000000))
    destination = tmp_path / "output"
    destination.mkdir()
    previous = destination / "note.txt"
    previous.write_bytes(b"preserve the previous output")
    report = run_selection(peare_gui_path, tmp_path, {
        "paths": ["note.txt"], "destination": str(destination), "conflict": 2,
        "replacement_source": str(originals[1][0]),
    }, source)
    assert report["failed"] == 1 and report["extracted"] == 0
    assert "source changed" in report["files"][0]["error"].lower()
    assert previous.read_bytes() == b"preserve the previous output"
    for path, digest in originals:
        assert hashlib.sha256(path.read_bytes()).digest() == digest


def test_worker_cannot_replace_the_open_source(peare_gui_path, tmp_path):
    tool = tar_executable()
    if not tool:
        pytest.skip("An independent tar writer is required")
    inputs = tmp_path / "inputs"
    inputs.mkdir()
    (inputs / "source.tar").write_bytes(b"plain payload, not a nested archive")
    source = tmp_path / "source.tar"
    result = subprocess.run([tool, "-cf", str(source), "-C", str(inputs), "source.tar"],
                            capture_output=True, text=True, timeout=30, check=False)
    assert result.returncode == 0, result.stdout + result.stderr
    before = hashlib.sha256(source.read_bytes()).digest()
    report = run_selection(peare_gui_path, tmp_path, {
        "paths": ["source.tar"], "destination": str(tmp_path), "conflict": 2,
    }, source)
    assert report["extracted"] == 0 and report["failed"] == 1
    assert hashlib.sha256(source.read_bytes()).digest() == before


def test_extraction_does_not_follow_output_link(peare_gui_path, tmp_path):
    destination = tmp_path / "extracted"
    destination.mkdir()
    sentinel = tmp_path / "sentinel.txt"
    sentinel.write_bytes(b"untouched")
    try:
        os.symlink(sentinel, destination / "root-readme.txt")
    except OSError:
        pytest.skip("Creating a symbolic link needs platform privileges")
    report = run_selection(peare_gui_path, tmp_path, {
        "paths": ["root-readme.txt"], "destination": str(destination), "conflict": 2,
    })
    assert report["failed"] == 1 and report["extracted"] == 0
    assert sentinel.read_bytes() == b"untouched"


@pytest.mark.skipif(os.name != "nt", reason="Windows directory junction")
@pytest.mark.parametrize("view", ["tree", "details"])
def test_extraction_does_not_follow_output_junction(peare_gui_path, tmp_path, view):
    destination = tmp_path / "extracted"
    destination.mkdir()
    outside = tmp_path / "outside"
    outside.mkdir()
    sentinel = outside / "settings.ini"
    sentinel.write_bytes(b"untouched")
    link = destination / "nested"
    _directory_junction(link, outside)
    try:
        report = run_selection(peare_gui_path, tmp_path, {
            "view": view, "paths": ["nested"], "destination": str(destination),
            "preserve_paths": True, "conflict": 2,
        })
        assert report["failed"] == 1 and report["extracted"] == 0
        assert any("unsafe" in row.get("error", "").lower() or "link" in row.get("error", "").lower()
                   for row in report["files"])
        assert list(outside.iterdir()) == [sentinel] and sentinel.read_bytes() == b"untouched"
    finally:
        link.rmdir()


@pytest.mark.parametrize("view", ["tree", "details"])
def test_batch_delete_is_one_archive_update(peare_gui_path, tmp_path, view):
    copy = tmp_path / "disposable.7z"
    shutil.copy2(ARCHIVE, copy)
    original_hash = hashlib.sha256(ARCHIVE.read_bytes()).hexdigest()
    report = run_selection(peare_gui_path, tmp_path, {
        "view": view, "paths": ["empty", "nested"], "operation": "delete",
    }, copy)
    assert report["completed"]
    result = subprocess.run(
        [sys.executable, str(ROOT / "tools/peare_agent.py"), "inspect", str(copy),
         "--hash-limit", "67108864"], capture_output=True, text=True, timeout=60, check=False,
    )
    assert result.returncode == 0, result.stdout + result.stderr
    resources = json.loads(result.stdout)["resources"]
    assert len(resources) == 1
    assert resources[0]["path"] == "root-readme.txt"
    assert resources[0]["sha256"] == HASHES["root-readme.txt"]
    assert hashlib.sha256(ARCHIVE.read_bytes()).hexdigest() == original_hash
