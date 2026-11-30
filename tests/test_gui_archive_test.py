import hashlib
import json
import os
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

import pytest

from test_writer import _seven_zip_executable
from external_tools import tar_executable


def _qt_environment(root, peare_gui_path):
    environment = dict(os.environ)
    environment["QT_QPA_PLATFORM"] = "offscreen"
    plugin_name = "qoffscreen.dll" if os.name == "nt" else (
        "libqoffscreen.dylib" if sys.platform == "darwin" else "libqoffscreen.so")
    configured = environment.get("QT_QPA_PLATFORM_PLUGIN_PATH")
    candidates = ([Path(configured)] if configured else []) + [
        root / "build-windows" / "test-plugins" / "platforms",
        peare_gui_path.parent / "platforms",
    ]
    plugin_directory = next((path for path in candidates if (path / plugin_name).is_file()), None)
    assert plugin_directory is not None, "Offscreen Qt plugin is missing"
    environment["QT_QPA_PLATFORM_PLUGIN_PATH"] = str(plugin_directory)
    return environment


def _directory_junction(link, target):
    assert os.name == "nt" and target.is_dir() and not link.exists()
    result = subprocess.run(
        ["cmd.exe", "/d", "/c", "mklink", "/J", str(link), str(target)],
        capture_output=True, text=True, timeout=15, check=False,
    )
    assert result.returncode == 0, result.stdout + result.stderr
    assert link.is_dir() and link.resolve() == target.resolve()


def _export_nested(peare_gui_path, source, destination, relative, **options):
    root = Path(__file__).resolve().parent.parent
    environment = _qt_environment(root, peare_gui_path)
    for name in ("SCOPE", "BROWSED", "DETAILS", "EXPECT_FAILURE"):
        environment["PEARE_GUI_TEST_EXPORT_" + name] = str(options.get(name.lower(), ""))
    environment["PEARE_GUI_TEST_CANCEL_EXPORT"] = str(options.get("cancel", ""))
    environment["PEARE_GUI_TEST_PASSWORD"] = str(options.get("password", ""))
    before = hashlib.sha256(source.read_bytes()).digest()
    result = subprocess.run(
        [str(peare_gui_path), "--gui-test-export-all", str(source), str(destination), relative],
        capture_output=True, text=True, env=environment, timeout=90, check=False,
    )
    assert result.returncode == 0, result.stdout + result.stderr
    report = json.loads(next(line.removeprefix("GUI_EXPORT_TEST ") for line in result.stdout.splitlines()
                             if line.startswith("GUI_EXPORT_TEST ")))
    assert report["uses_worker"] and report["interactive_priority"] and report["gui_heartbeats"] > 0
    assert hashlib.sha256(source.read_bytes()).digest() == before
    return report


@pytest.mark.parametrize("width", [900, 1280])
def test_browser_filter_sort_navigation_and_panes(peare_gui_path, tmp_path, width):
    root = Path(__file__).resolve().parent.parent
    folder = tmp_path / "browser"
    folder.mkdir()
    (folder / "subfolder").mkdir()
    (folder / "subfolder" / "child.txt").write_text("child", encoding="ascii")
    for name, size in [("item2.txt", 9), ("item10.txt", 1200), ("Other.txt", 200)]:
        (folder / name).write_text("x" * size, encoding="ascii")
    environment = _qt_environment(root, peare_gui_path)
    environment["PEARE_GUI_TEST_WIDTH"] = str(width)
    environment["PEARE_GUI_SETTINGS_FILE"] = str(tmp_path / "workspace.ini")
    result = subprocess.run(
        [str(peare_gui_path), "--gui-test-browser", str(folder),
         str(tmp_path / f"browser-{width}.png")],
        capture_output=True, text=True, env=environment, timeout=60, check=False,
    )
    assert result.returncode == 0, result.stdout + result.stderr
    assert "GUI browser filter, sorting, navigation and pane checks passed" in result.stdout


def test_gui_archive_test_reads_7z_entries(peare_gui_path):
    root = Path(__file__).resolve().parent.parent
    archive = root / "tests" / "formats" / "7z" / "fixtures" / "explicit-directories.7z"
    result = subprocess.run(
        [str(peare_gui_path), "--gui-test-archive", str(archive)],
        capture_output=True, text=True, env=_qt_environment(root, peare_gui_path),
        timeout=90, check=False,
    )
    output = result.stdout + result.stderr
    assert result.returncode == 0, output
    assert "GUI archive test passed:" in result.stdout


@pytest.mark.parametrize("cancel", [False, True])
def test_gui_archive_test_worker_and_cancellation(peare_gui_path, tmp_path, cancel):
    root = Path(__file__).resolve().parent.parent
    tool = tar_executable()
    if not tool:
        pytest.skip("An independent tar writer is required")
    inputs = tmp_path / "inputs"
    inputs.mkdir()
    payload = b"archive worker input\n" * (512 * 1024)
    (inputs / "payload.txt").write_bytes(payload)
    (inputs / "empty.txt").touch()
    archive = tmp_path / "independent.tar"
    result = subprocess.run([tool, "-cf", str(archive), "-C", str(inputs), "payload.txt", "empty.txt"],
                            capture_output=True, text=True, timeout=30, check=False)
    assert result.returncode == 0, result.stdout + result.stderr
    before = hashlib.sha256(archive.read_bytes()).digest()
    environment = _qt_environment(root, peare_gui_path)
    environment["PEARE_GUI_TEST_CANCEL_ARCHIVE"] = "1" if cancel else "0"
    result = subprocess.run([str(peare_gui_path), "--gui-test-archive", str(archive)],
                            capture_output=True, text=True, env=environment, timeout=60, check=False)
    assert result.returncode == 0, result.stdout + result.stderr
    report = json.loads(next(line.removeprefix("GUI_ARCHIVE_TEST ") for line in result.stdout.splitlines()
                             if line.startswith("GUI_ARCHIVE_TEST ")))
    (tmp_path / "worker-report.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    assert report["uses_worker"] and report["interactive_priority"] and report["heartbeats"] > 0
    assert report["cancelled"] == cancel
    if not cancel:
        assert report["resources"] == 2 and report["bytes"] == len(payload)
    assert hashlib.sha256(archive.read_bytes()).digest() == before
    assert sorted(path.name for path in tmp_path.iterdir()) == ["independent.tar", "inputs", "worker-report.json"]


def test_gui_archive_test_accepts_empty_directory(peare_gui_path, tmp_path):
    root = Path(__file__).resolve().parent.parent
    tool = tar_executable()
    if not tool:
        pytest.skip("An independent tar writer is required")
    (tmp_path / "empty").mkdir()
    archive = tmp_path / "empty.tar"
    result = subprocess.run([tool, "-cf", str(archive), "-C", str(tmp_path), "empty"],
                            capture_output=True, text=True, timeout=30, check=False)
    assert result.returncode == 0, result.stdout + result.stderr
    before = hashlib.sha256(archive.read_bytes()).digest()
    result = subprocess.run([str(peare_gui_path), "--gui-test-archive", str(archive)],
                            capture_output=True, text=True, env=_qt_environment(root, peare_gui_path),
                            timeout=60, check=False)
    assert result.returncode == 0, result.stdout + result.stderr
    report = json.loads(next(line.removeprefix("GUI_ARCHIVE_TEST ") for line in result.stdout.splitlines()
                             if line.startswith("GUI_ARCHIVE_TEST ")))
    assert report["resources"] == 1 and report["bytes"] == 0 and not report["cancelled"]
    assert hashlib.sha256(archive.read_bytes()).digest() == before


def test_gui_archive_test_reuses_password_in_independent_worker(peare_gui_path, tmp_path):
    tool = _seven_zip_executable()
    if not tool:
        pytest.skip("7-Zip is required for the independent encrypted sample")
    root = Path(__file__).resolve().parent.parent
    payload = tmp_path / "secret.txt"
    payload.write_bytes(b"encrypted archive test payload\n")
    source = tmp_path / "encrypted.7z"
    password = "Archive-worker-password"
    result = subprocess.run([tool, "a", "-t7z", "-mhe=on", "-p" + password, str(source), str(payload)],
                            capture_output=True, text=True, timeout=30, check=False)
    assert result.returncode == 0, result.stdout + result.stderr
    before = hashlib.sha256(source.read_bytes()).digest()
    environment = _qt_environment(root, peare_gui_path)
    environment["PEARE_GUI_TEST_PASSWORD"] = password
    result = subprocess.run([str(peare_gui_path), "--gui-test-archive", str(source)],
                            capture_output=True, text=True, env=environment, timeout=60, check=False)
    assert result.returncode == 0, result.stdout + result.stderr
    report = json.loads(next(line.removeprefix("GUI_ARCHIVE_TEST ") for line in result.stdout.splitlines()
                             if line.startswith("GUI_ARCHIVE_TEST ")))
    assert report["uses_worker"] and report["resources"] == 1 and report["bytes"] == payload.stat().st_size
    assert password not in result.stdout + result.stderr
    assert hashlib.sha256(source.read_bytes()).digest() == before


def test_selecting_nested_disk_stays_lazy_until_expanded(peare_gui_path):
    root = Path(__file__).resolve().parent.parent
    archive = root / "tests" / "formats" / "floppy" / "fixtures" / "FD14-Floppy.zip"
    result = subprocess.run(
        [str(peare_gui_path), "--gui-test-nested-selection", str(archive),
         "720k/x86BOOT.img"],
        capture_output=True, text=True, env=_qt_environment(root, peare_gui_path),
        timeout=90, check=False,
    )
    output = result.stdout + result.stderr
    assert result.returncode == 0, output
    assert "Nested selection stayed lazy until expansion" in result.stdout


def test_extracting_nested_disk_preserves_original_bytes(peare_gui_path, tmp_path):
    root = Path(__file__).resolve().parent.parent
    archive = root / "tests" / "formats" / "floppy" / "fixtures" / "FD14-Floppy.zip"
    exported = tmp_path / "x86BOOT.img"
    result = subprocess.run(
        [str(peare_gui_path), "--gui-test-nested-selection", str(archive),
         "720k/x86BOOT.img", str(exported)],
        capture_output=True, text=True, env=_qt_environment(root, peare_gui_path),
        timeout=90, check=False,
    )
    output = result.stdout + result.stderr
    assert result.returncode == 0, output
    assert exported.is_file()
    with zipfile.ZipFile(archive) as source:
        expected = source.read("720k/x86BOOT.img")
    actual = exported.read_bytes()
    assert len(actual) == len(expected)
    assert hashlib.sha256(actual).digest() == hashlib.sha256(expected).digest()


def test_export_all_streams_nested_resources(peare_gui_path, tmp_path):
    root = Path(__file__).resolve().parent.parent
    archive = root / "tests" / "formats" / "floppy" / "fixtures" / "FD14-Floppy.zip"
    expected_manifest = root / "tests" / "formats" / "floppy" / "expected" / "FD14-Floppy.json"
    expected_tree = json.loads(expected_manifest.read_text(encoding="utf-8"))["tree"]
    expected_hash = next(
        entry["sha256"] for entry in expected_tree
        if entry["path"] == "720k/x86BOOT.img/KERNEL.SYS")
    destination = tmp_path / "export-all"
    destination.mkdir()
    report = _export_nested(peare_gui_path, archive, destination,
                            "720k/x86BOOT.img/KERNEL.SYS", expect_failure="1")
    unsupported = json.loads((root / "tests/formats/floppy/oracles/7zip-19-original-file-hashes.json")
                             .read_text(encoding="utf-8"))["files"]
    failures = [row for row in report["files"] if row["status"] == "Failed"]
    assert {row["path"] for row in failures} == set(unsupported)
    assert report["failed"] == 8 and report["extracted"] > 0
    assert all(row["error"] == "Unable to open input" for row in failures)
    exported = destination / "FD14-Floppy_resources" / "720k" / "x86BOOT.img" / "KERNEL.SYS"
    assert hashlib.sha256(exported.read_bytes()).hexdigest() == expected_hash


@pytest.mark.parametrize("details", ["0", "1"])
@pytest.mark.parametrize("browsed", ["0", "1"])
def test_export_nested_archive_keeps_browser_unchanged(peare_gui_path, tmp_path, details, browsed):
    root = Path(__file__).resolve().parent.parent
    tool = tar_executable()
    if not tool:
        pytest.skip("An independent tar writer is required")
    inner = root / "tests/formats/7z/fixtures/explicit-directories.7z"
    source = tmp_path / "outer.tar"
    result = subprocess.run([tool, "-cf", str(source), "-C", str(inner.parent), inner.name],
                            capture_output=True, text=True, timeout=30, check=False)
    assert result.returncode == 0, result.stdout + result.stderr
    destination = tmp_path / "export"
    destination.mkdir()
    relative = inner.name + "/nested/settings.ini"
    report = _export_nested(peare_gui_path, source, destination, relative,
                            scope=inner.name, browsed=browsed, details=details)
    assert report["failed"] == 0 and report["extracted"] == 3 and not report["cancelled"]
    manifest = json.loads((root / "tests/formats/7z/expected/explicit-directories.json").read_text(encoding="utf-8"))
    for entry in manifest["tree"]:
        if entry["sha256"]:
            output = destination / "outer_resources" / inner.name / entry["path"]
            assert hashlib.sha256(output.read_bytes()).hexdigest() == entry["sha256"]
    repeated = _export_nested(peare_gui_path, source, destination,
                              inner.name + "/nested/settings_2.ini", scope=inner.name,
                              browsed=browsed, details=details)
    assert repeated["failed"] == 0 and repeated["extracted"] == 3
    assert (destination / "outer_resources" / inner.name / "nested/settings.ini").read_bytes() == (
        destination / "outer_resources" / inner.name / "nested/settings_2.ini").read_bytes()


@pytest.mark.parametrize("details", ["0", "1"])
def test_export_folder_scope_and_output_errors(peare_gui_path, tmp_path, details):
    root = Path(__file__).resolve().parent.parent
    source = root / "tests/formats/7z/fixtures/explicit-directories.7z"
    destination = tmp_path / "export"
    destination.mkdir()
    report = _export_nested(peare_gui_path, source, destination, "copyright.txt",
                            scope="nested/deep", details=details)
    assert report["failed"] == 0 and report["extracted"] == 1
    output = destination / "explicit-directories_resources"
    assert [path.name for path in output.iterdir()] == ["copyright.txt"]
    (output / "settings.ini").mkdir()
    report = _export_nested(peare_gui_path, source, destination, "deep/copyright.txt",
                            scope="nested", details=details, expect_failure="1")
    assert report["failed"] == 1 and report["extracted"] == 1
    failure = next(row for row in report["files"] if row["status"] == "Failed")
    assert Path(failure["path"]) == output / "settings.ini"
    assert "directory, link or source" in failure["error"]
    assert (output / "settings.ini").is_dir()


@pytest.mark.parametrize("cancel", [False, True])
def test_export_nested_plain_files_empty_folders_and_cancel(peare_gui_path, tmp_path, cancel):
    tool = tar_executable()
    if not tool:
        pytest.skip("An independent tar writer is required")
    inputs = tmp_path / "inputs"
    (inputs / "empty").mkdir(parents=True)
    payload = b"nested export worker input\n" * (256 * 1024)
    (inputs / "payload.txt").write_bytes(payload)
    source = tmp_path / "plain.tar"
    result = subprocess.run([tool, "-cf", str(source), "-C", str(inputs), "empty", "payload.txt"],
                            capture_output=True, text=True, timeout=30, check=False)
    assert result.returncode == 0, result.stdout + result.stderr
    destination = tmp_path / "export"
    output = destination / "plain_resources"
    output.mkdir(parents=True)
    previous = output / "payload.txt"
    previous.write_bytes(b"previous destination")
    report = _export_nested(peare_gui_path, source, destination, "payload_2.txt", cancel="1" if cancel else "0")
    assert report["failed"] == 0 and report["cancelled"] == cancel
    assert previous.read_bytes() == b"previous destination"
    if cancel:
        assert report["extracted"] == 0
        assert not (output / "payload_2.txt").exists()
    else:
        assert report["extracted"] == 1 and (output / "empty").is_dir()
        assert (output / "payload_2.txt").read_bytes() == payload
    assert not any(path.name.startswith(".") for path in output.rglob("*"))


@pytest.mark.parametrize("nested", [False, True])
def test_export_nested_password_reuse_or_explicit_error(peare_gui_path, tmp_path, nested):
    tool = _seven_zip_executable()
    if not tool:
        pytest.skip("7-Zip is required for the independent encrypted sample")
    payload = tmp_path / "secret.txt"
    payload.write_bytes(b"encrypted nested export payload\n")
    encrypted = tmp_path / "encrypted.7z"
    password = "Export-worker-password"
    result = subprocess.run([tool, "a", "-t7z", "-mhe=on", "-p" + password, str(encrypted), str(payload)],
                            capture_output=True, text=True, timeout=30, check=False)
    assert result.returncode == 0, result.stdout + result.stderr
    source = encrypted
    if nested:
        tar = tar_executable()
        if not tar:
            pytest.skip("An independent tar writer is required")
        source = tmp_path / "outer.tar"
        result = subprocess.run([tar, "-cf", str(source), "-C", str(tmp_path), encrypted.name],
                                capture_output=True, text=True, timeout=30, check=False)
        assert result.returncode == 0, result.stdout + result.stderr
    destination = tmp_path / "export"
    destination.mkdir()
    report = _export_nested(peare_gui_path, source, destination, "secret.txt",
                            password="" if nested else password, expect_failure="1" if nested else "0")
    assert password not in json.dumps(report)
    if nested:
        assert report["failed"] == 1 and report["extracted"] == 0
        assert "password" in report["files"][0]["error"].lower()
    else:
        assert report["failed"] == 0 and report["extracted"] == 1
        assert (destination / "encrypted_resources/secret.txt").read_bytes() == payload.read_bytes()


def test_export_nested_depth_limit_is_an_error(peare_gui_path, tmp_path):
    tool = tar_executable()
    if not tool:
        pytest.skip("An independent tar writer is required")
    payload = tmp_path / "leaf.txt"
    payload.write_bytes(b"depth-limit payload\n")
    source = payload
    for level in range(34):
        directory = tmp_path / str(level)
        directory.mkdir()
        target = directory / "x.tar"
        result = subprocess.run([tool, "-cf", str(target), "-C", str(source.parent), source.name],
                                capture_output=True, text=True, timeout=30, check=False)
        assert result.returncode == 0, result.stdout + result.stderr
        source = target
    destination = tmp_path / "export"
    destination.mkdir()
    report = _export_nested(peare_gui_path, source, destination, "leaf.txt", expect_failure="1")
    assert report["failed"] == 1 and report["extracted"] == 0 and not report["cancelled"]
    assert "depth limit" in report["files"][0]["error"].lower()
    assert not list(destination.rglob("leaf.txt"))


def test_export_nested_rejects_linked_generated_root(peare_gui_path, tmp_path):
    root = Path(__file__).resolve().parent.parent
    source = root / "tests/formats/7z/fixtures/explicit-directories.7z"
    destination = tmp_path / "export"
    destination.mkdir()
    outside = tmp_path / "outside"
    outside.mkdir()
    try:
        (destination / "explicit-directories_resources").symlink_to(outside, target_is_directory=True)
    except OSError:
        pytest.skip("Directory symbolic-link creation is not permitted")
    report = _export_nested(peare_gui_path, source, destination, "root-readme.txt", expect_failure="1")
    assert report["failed"] == 1 and report["extracted"] == 0
    assert "link" in report["files"][0]["error"].lower()
    assert not list(outside.iterdir())


@pytest.mark.skipif(os.name != "nt", reason="Windows directory junction")
def test_export_nested_rejects_junction_generated_root(peare_gui_path, tmp_path):
    source = Path(__file__).resolve().parent.parent / "tests/formats/7z/fixtures/explicit-directories.7z"
    destination = tmp_path / "export"
    destination.mkdir()
    outside = tmp_path / "outside"
    outside.mkdir()
    link = destination / "explicit-directories_resources"
    _directory_junction(link, outside)
    try:
        report = _export_nested(peare_gui_path, source, destination, "root-readme.txt", expect_failure="1")
        assert report["failed"] == 1 and report["extracted"] == 0
        assert "link" in report["files"][0]["error"].lower()
        assert not list(outside.iterdir())
    finally:
        link.rmdir()


@pytest.mark.parametrize("nested", [False, True])
@pytest.mark.skipif(os.name != "nt", reason="Uses the MSVC-built Windows GUI as a real PE input")
def test_export_nested_pe_resources_preserve_abi_hierarchy(peare_gui_path, peare_lib, tmp_path, nested):
    source = peare_gui_path
    opener = peare_lib.open_file(str(source))
    assert opener is not None
    try:
        resources = [entry for entry in opener.normalized_tree(recurse_containers=False)
                     if entry["path"].startswith(".rsrc/") and entry["sha256"]]
    finally:
        opener.close()
    assert resources, "The compiler-built GUI must have real PE resources"
    if nested:
        tool = tar_executable()
        if not tool:
            pytest.skip("An independent tar writer is required")
        source = tmp_path / "outer.tar"
        result = subprocess.run([tool, "-cf", str(source), "-C", str(peare_gui_path.parent), peare_gui_path.name],
                                capture_output=True, text=True, timeout=30, check=False)
        assert result.returncode == 0, result.stdout + result.stderr
    destination = tmp_path / "export"
    destination.mkdir()
    prefix = peare_gui_path.name + "/" if nested else ""
    report = _export_nested(peare_gui_path, source, destination, prefix + "headers.bin")
    assert report["failed"] == 0 and not report["cancelled"]
    output = destination / (source.stem + "_resources") / prefix
    assert (output / ".rsrc").is_dir()
    files = [path for path in (output / ".rsrc").rglob("*") if path.is_file()]
    assert len(files) == len(resources)
    for entry in resources:
        path = output / entry["path"]
        candidates = ([path] if path.is_file() else []) + list(path.parent.glob(path.name + ".*"))
        assert len(candidates) == 1, entry["path"]
        assert hashlib.sha256(candidates[0].read_bytes()).hexdigest() == entry["sha256"]


def test_gui_preview_layout_at_minimum_window_size(peare_gui_path, tmp_path):
    root = Path(__file__).resolve().parent.parent
    environment = _qt_environment(root, peare_gui_path)
    environment["PEARE_GUI_TEST_WIDTH"] = "900"
    environment["PEARE_GUI_TEST_HEIGHT"] = "560"
    output_directory = tmp_path / "minimum-window"
    result = subprocess.run(
        [sys.executable, str(root / "tests" / "run_gui_preview_tests.py"),
         "--exe", str(peare_gui_path), "--manifest",
         str(root / "tests" / "formats" / "pe" / "gui-preview-cases.json"),
         "--output-dir", str(output_directory),
         "--report", str(output_directory / "report.json")],
        capture_output=True, text=True, env=environment, timeout=90, check=False,
    )
    output = result.stdout + result.stderr
    assert result.returncode == 0, output
    assert "1 passed, 0 failed" in result.stdout
