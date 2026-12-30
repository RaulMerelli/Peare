import ctypes as C
import hashlib
import json
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

import pytest

from test_gui_archive_test import _qt_environment
from test_writer import writer_lib, _WriterFormat, _WriterVariant
from test_writer import _seven_zip_executable

ROOT = Path(__file__).resolve().parents[1]
ARCHIVE = ROOT / "tests/formats/7z/fixtures/explicit-directories.7z"

def run_creation(executable, output, scenario, *, scale="1", source=ARCHIVE, timeout=90):
    environment = _qt_environment(ROOT, executable)
    environment["QT_SCALE_FACTOR"] = scale
    configuration = output / "scenario.json"
    report = output / "report.json"
    configuration.write_text(json.dumps(dict(scenario, operation="create_dialog")), encoding="utf-8")
    result = subprocess.run([str(executable), "--gui-test-selection", str(source), str(configuration),
                             str(report), str(output / "dialog.png")],
                            capture_output=True, text=True, env=environment, timeout=timeout, check=False)
    assert result.returncode == 0, result.stdout + result.stderr
    outcome = json.loads(report.read_text(encoding="utf-8"))
    assert outcome["status_fits"], outcome
    return outcome

@pytest.mark.parametrize("scale", ["1", "1.5"])
def test_creation_catalogue_matches_public_abi(peare_gui_path, writer_lib, tmp_path, scale):
    source = tmp_path / "payload.txt"
    source.write_text("creation catalogue input", encoding="ascii")
    destination = tmp_path / "custom.name.zip"
    before = hashlib.sha256(ARCHIVE.read_bytes()).digest()
    report = run_creation(peare_gui_path, tmp_path, {
        "sources": [str(source)], "destination": str(destination), "catalogue": True, "dialog_width": 560,
    }, scale=scale)
    catalogue = report["catalogue"]
    assert len(catalogue) == writer_lib.peare_writer_create_format_count()
    for index, row in enumerate(catalogue):
        descriptor = _WriterFormat()
        assert writer_lib.peare_writer_get_create_format(index, C.byref(descriptor)) == 0
        assert row["id"] == descriptor.id.decode()
        assert row["extension"] == descriptor.extension.decode()
        for key, count_method, get_method in [
            ("variants", writer_lib.peare_writer_create_variant_count, writer_lib.peare_writer_get_create_variant),
            ("filesystems", writer_lib.peare_writer_create_filesystem_count, writer_lib.peare_writer_get_create_filesystem),
        ]:
            expected = []
            for offset in range(count_method(descriptor.id)):
                variant = _WriterVariant()
                assert get_method(descriptor.id, offset, C.byref(variant)) == 0
                expected.append(variant.id.decode())
            assert row[key] == expected
        assert row["filesystem_visible"] == bool(row["filesystems"])
        assert Path(row["destination"]) == tmp_path / ("custom.name." + row["extension"])
    assert report["source_unchanged"] and not report["uses_worker"] and not report["error"]
    assert report["initial"]["valid"] and report["initial"]["sources"] == 0
    assert "Empty output:" in report["initial"]["status"]
    assert not destination.exists()
    assert hashlib.sha256(ARCHIVE.read_bytes()).digest() == before

@pytest.mark.parametrize("view", ["tree", "details"])
def test_creation_rejects_source_and_invalid_destinations(peare_gui_path, tmp_path, view):
    source = tmp_path / "input.7z"
    shutil.copy2(ARCHIVE, source)
    other = tmp_path / "existing.7z"
    shutil.copy2(ARCHIVE, other)
    directory = tmp_path / "folder.7z"
    directory.mkdir()
    parent = tmp_path / "parent.txt"
    parent.write_text("not a folder", encoding="ascii")
    destination = tmp_path / "new.7z"
    before = {path: hashlib.sha256(path.read_bytes()).digest() for path in [source, other, ARCHIVE, parent]}
    targets = ["", str(source), str(ARCHIVE), str(directory), str(parent / "out.7z"),
               str(tmp_path / "missing/out.7z"), str(other), str(destination)]
    report = run_creation(peare_gui_path, tmp_path, {
        "view": view, "sources": [str(source)], "format": "7z", "destination": str(destination), "targets": targets,
    })
    assert [row["valid"] for row in report["targets"]] == [False] * 6 + [True, True]
    for row in report["targets"][:6]:
        assert row["status"] and row["invalid_kept_open"]
    assert report["source_unchanged"] and not report["error"] and not destination.exists()
    assert before == {path: hashlib.sha256(path.read_bytes()).digest() for path in before}

@pytest.mark.parametrize("field", ["destination", "name", "source"])
def test_creation_rejects_c_string_truncation(peare_gui_path, tmp_path, field):
    opened = tmp_path / "original.7z"
    shutil.copy2(ARCHIVE, opened)
    payload = tmp_path / "payload.txt"
    payload.write_bytes(b"must not overwrite the open source\n")
    output = tmp_path / "created.zip"
    before = opened.read_bytes()
    scenario = {"sources": [str(payload)], "format": "zip", "destination": str(output), "create": True}
    if field == "destination":
        scenario["destination"] = str(opened) + "\u0000.zip"
    elif field == "name":
        scenario["names"] = ["payload.txt\u0000hidden.txt"]
    else:
        scenario["sources"] = [str(payload) + "\u0000suffix"]
    report = run_creation(peare_gui_path, tmp_path, scenario, source=opened)
    assert not report["final"]["valid"] and "unsupported character" in report["final"]["status"]
    assert report["source_unchanged"] and not report["uses_worker"] and not report["error"]
    assert opened.read_bytes() == before and not output.exists()
    assert payload.read_bytes() == b"must not overwrite the open source\n"

@pytest.mark.parametrize("scale", ["1", "1.5"])
def test_creation_password_validation_and_explicit_intent(peare_gui_path, tmp_path, scale):
    source = tmp_path / "payload.txt"
    source.write_text("password UI input", encoding="ascii")
    output = tmp_path / "cancelled.7z"
    secret = "Creation-\u00e8-\u65e5-2026"
    report = run_creation(peare_gui_path, tmp_path, {
        "sources": [str(source)], "format": "7z", "destination": str(output), "dialog_width": 520,
        "security_steps": [
            {"encrypt": True},
            {"password": secret, "confirmation": "different"},
            {"confirmation": secret},
            {"show_password": True},
            {"show_password": False},
            {"format": "zip"},
            {"format": "7z"},
            {"password": "invalid\u0000password", "confirmation": "invalid\u0000password"},
            {"format": "tar"},
            {"encrypt": False},
        ],
    }, scale=scale)
    rows = report["security_steps"]
    assert [row["valid"] for row in rows] == [False, False, True, True, True, False, False, False, False, True]
    for row in rows:
        if not row["valid"]:
            assert row["invalid_kept_open"]
    assert rows[0]["password_visible"] and rows[0]["password_enabled"]
    assert rows[1]["password_masked"] and rows[1]["confirmation_masked"]
    assert not rows[3]["password_masked"] and not rows[3]["confirmation_masked"]
    assert rows[4]["password_masked"] and rows[4]["confirmation_masked"]
    assert rows[5]["encrypt"] and rows[5]["password_empty"] and rows[5]["confirmation_empty"]
    assert not rows[5]["password_enabled"]
    assert rows[6]["password_empty"] and rows[6]["password_enabled"]
    assert rows[2]["security_method"] == "AES-256 (including file names)"
    assert not rows[-1]["encrypt"] and not rows[-1]["password_visible"]
    assert report["final"]["password_masked"] and not output.exists()
    serialized = (tmp_path / "report.json").read_text(encoding="utf-8")
    assert secret not in serialized and "different" not in serialized and "invalid\\u0000password" not in serialized

@pytest.mark.parametrize("format_id,encrypt,confirmation", [("zip", True, "correct"), ("7z", True, "wrong"), ("7z", True, "correct")])
def test_creation_invalid_encryption_or_cancel_never_creates_output(peare_gui_path, tmp_path, format_id, encrypt, confirmation):
    source = tmp_path / "payload.txt"
    source.write_text("unchanged payload", encoding="ascii")
    output = tmp_path / ("cancelled." + format_id)
    report = run_creation(peare_gui_path, tmp_path, {
        "sources": [str(source)], "format": format_id, "destination": str(output),
        "encrypt": encrypt, "password": "correct", "confirmation": confirmation,
        "create": confirmation == "wrong" or format_id == "zip",
    })
    assert report["source_unchanged"] and not report["uses_worker"] and not output.exists()
    assert source.read_text(encoding="ascii") == "unchanged payload"

@pytest.mark.parametrize("scale", ["1", "1.5"])
def test_creation_encrypted_7z_worker_opens_result_with_password(peare_gui_path, peare_lib, tmp_path, scale):
    source = tmp_path / "payload.txt"
    source.write_bytes(b"encrypted GUI creation payload\n")
    output = tmp_path / "encrypted.7z"
    secret = "Creation-\u00e8-\u65e5-2026"
    report = run_creation(peare_gui_path, tmp_path, {
        "sources": [str(source)], "format": "7z", "variant": "lzma2-1", "destination": str(output),
        "encrypt": True, "password": secret, "confirmation": secret, "create": True, "dialog_width": 520,
    }, scale=scale)
    assert not report["error"] and Path(report["source"]) == output
    assert report["uses_worker"] and report["interactive_priority"] and report["gui_heartbeats"] > 0
    assert report["final"]["password_masked"] and report["progress_dialogs"] == 0
    with peare_lib.open_file(str(output), password=secret) as opened:
        rows = {row["path"]: row["sha256"] for row in opened.normalized_tree()}
    assert rows == {source.name: hashlib.sha256(source.read_bytes()).hexdigest()}
    seven_zip = _seven_zip_executable()
    if seven_zip:
        extracted = subprocess.run([seven_zip, "x", "-so", f"-p{secret}", str(output), source.name],
                                   capture_output=True, timeout=60, check=False)
        assert extracted.returncode == 0 and extracted.stdout == source.read_bytes()
    assert secret not in (tmp_path / "report.json").read_text(encoding="utf-8")

@pytest.mark.parametrize("view", ["tree", "details"])
def test_creation_encrypted_7z_retains_credentials_for_complete_cud(peare_gui_path, peare_lib, tmp_path, view):
    source = tmp_path / "original.txt"
    source.write_bytes(b"original encrypted payload\n")
    added = tmp_path / "added.txt"
    added.write_bytes(b"added encrypted payload\n")
    added_folder = tmp_path / "added-folder"
    added_folder.mkdir()
    (added_folder / "empty").mkdir()
    folder_payload = added_folder / "inside.txt"
    folder_payload.write_bytes(b"added encrypted folder payload\n")
    replacement = tmp_path / "replacement.txt"
    replacement.write_bytes(b"replacement encrypted payload\n")
    output = tmp_path / "created.7z"
    secret = "Creation-\u00e8-\u65e5-2026"
    before = hashlib.sha256(ARCHIVE.read_bytes()).digest()
    operations = [
        {"type": "create_container", "format": "7z", "variant": "lzma2-1", "destination": str(output),
         "sources": [str(source)], "password": secret, "expect_present": source.name},
        {"type": "create_directory", "name": "folder", "expect_present": "folder"},
        {"type": "create_file", "name": "empty.txt", "expect_present": "empty.txt"},
        {"type": "add_files", "sources": [str(added)], "destination": "", "expect_present": added.name},
        {"type": "add_files", "sources": [str(added_folder)], "destination": "", "expect_present": "added-folder/inside.txt"},
        {"type": "rename", "path": source.name, "name": "renamed.txt", "expect_present": "renamed.txt", "expect_absent": source.name},
        {"type": "replace", "path": "renamed.txt", "source": str(replacement), "expect_present": "renamed.txt"},
        {"type": "delete", "path": "empty.txt", "expect_absent": "empty.txt"},
        {"type": "delete", "path": "folder", "expect_absent": "folder"},
    ]
    scenario = tmp_path / "scenario.json"
    scenario.write_text(json.dumps({"view": view, "operations": operations}), encoding="utf-8")
    output_dir = tmp_path / "cud"
    report_path = output_dir / "writer-test-report.json"
    result = subprocess.run([sys.executable, str(ROOT / "tests/run_gui_writer_tests.py"),
                             "--exe", str(peare_gui_path), "--image", str(ARCHIVE),
                             "--scenario", str(scenario), "--output-dir", str(output_dir), "--timeout", "90"],
                            capture_output=True, text=True, env=_qt_environment(ROOT, peare_gui_path), timeout=100, check=False)
    assert result.returncode == 0, result.stdout + result.stderr
    report = json.loads(report_path.read_text(encoding="utf-8"))
    assert len(report["operations"]) == len(operations) and all(row["passed"] for row in report["operations"])
    assert all(row["icons_paused"] for row in report["operations"] if row["type"] == "add_files")
    for row in report["operations"]:
        if row["type"] in {"create_directory", "create_file", "rename", "replace", "delete"}:
            assert row["uses_worker"] and row["interactive_priority"] and row["icons_paused"]
            assert row["heartbeats"] > 0 and row["progress_dialogs"] == 0
    assert secret not in report_path.read_text(encoding="utf-8")
    with peare_lib.open_file(str(output), password=secret) as opened:
        rows = {row["path"]: row["sha256"] for row in opened.normalized_tree()}
    assert rows == {"renamed.txt": hashlib.sha256(replacement.read_bytes()).hexdigest(),
                    added.name: hashlib.sha256(added.read_bytes()).hexdigest(), "added-folder": "",
                    "added-folder/empty": "", "added-folder/inside.txt": hashlib.sha256(folder_payload.read_bytes()).hexdigest()}
    assert hashlib.sha256(ARCHIVE.read_bytes()).digest() == before
    seven_zip = _seven_zip_executable()
    if seven_zip:
        for name, payload in [("renamed.txt", replacement.read_bytes()), (added.name, added.read_bytes()),
                              ("added-folder/inside.txt", folder_payload.read_bytes())]:
            extracted = subprocess.run([seven_zip, "x", "-so", f"-p{secret}", str(output), name],
                                       capture_output=True, timeout=60, check=False)
            assert extracted.returncode == 0 and extracted.stdout == payload

@pytest.mark.parametrize("view", ["tree", "details"])
def test_archive_update_worker_failure_preserves_source(peare_gui_path, tmp_path, view):
    operations = [
        {"type": "rename", "path": "nested", "name": ".", "expect_error": True,
         "expect_present": "nested/settings.ini"},
        {"type": "replace", "path": "root-readme.txt", "source": str(tmp_path / "missing.txt"),
         "expect_error": True, "expect_present": "root-readme.txt"},
        {"type": "create_file", "name": ".", "expect_error": True,
         "expect_present": "root-readme.txt"},
    ]
    scenario = tmp_path / "failed-updates.json"
    scenario.write_text(json.dumps({"view": view, "operations": operations}), encoding="utf-8")
    output_dir = tmp_path / "failed-updates"
    before = ARCHIVE.read_bytes()
    result = subprocess.run([sys.executable, str(ROOT / "tests/run_gui_writer_tests.py"),
                             "--exe", str(peare_gui_path), "--image", str(ARCHIVE),
                             "--scenario", str(scenario), "--output-dir", str(output_dir), "--timeout", "90"],
                            capture_output=True, text=True, env=_qt_environment(ROOT, peare_gui_path),
                            timeout=100, check=False)
    assert result.returncode == 0, result.stdout + result.stderr
    report = json.loads((output_dir / "writer-test-report.json").read_text(encoding="utf-8"))
    assert report["stage"] == "complete" and len(report["operations"]) == len(operations)
    for row in report["operations"]:
        assert row["passed"] and row["error"]
        assert row["uses_worker"] and row["interactive_priority"] and row["icons_paused"]
        assert row["heartbeats"] > 0 and row["progress_dialogs"] == 0
    assert Path(report["image"]).read_bytes() == before == ARCHIVE.read_bytes()


@pytest.mark.parametrize("destination", ["backup.name.zip", "backup.tar.gz", "explicit.custom", "no-extension"])
def test_creation_preserves_explicit_names_and_compound_suffixes(peare_gui_path, tmp_path, destination):
    source = tmp_path / "payload.txt"
    source.write_text("destination naming input", encoding="ascii")
    output = tmp_path / destination
    report = run_creation(peare_gui_path, tmp_path, {"sources": [str(source)], "destination": str(output)})
    assert report["final"]["valid"]
    expected = output if destination != "no-extension" else tmp_path / "no-extension.zip"
    assert Path(report["final"]["destination"]) == expected
    assert not expected.exists() and report["source_unchanged"]

@pytest.mark.parametrize("remove,valid", [(0, True), (1, True), (2, True)])
def test_creation_source_list_deduplicates_and_removes(peare_gui_path, tmp_path, remove, valid):
    sources = [tmp_path / f"input-{index}.txt" for index in range(3)]
    for source in sources:
        source.write_text(source.name, encoding="ascii")
    report = run_creation(peare_gui_path, tmp_path, {
        "sources": [str(path) for path in sources + sources], "destination": str(tmp_path / "result.zip"), "remove": remove,
    })
    assert report["final"]["sources"] == 2 and report["final"]["valid"] == valid
    assert report["source_unchanged"] and not report["uses_worker"]

def test_creation_large_source_list_has_exact_unique_inputs(peare_gui_path, tmp_path):
    inputs = tmp_path / "inputs"
    inputs.mkdir()
    sources = []
    for index in range(2048):
        path = inputs / f"entry-{index:04}.txt"
        path.write_text("large input list payload", encoding="ascii")
        sources.append(str(path))
    report = run_creation(peare_gui_path, tmp_path, {
        "sources": sources + sources, "destination": str(tmp_path / "large.zip"),
    }, timeout=300)
    assert report["final"]["sources"] == len(sources) and report["final"]["valid"]
    assert report["source_unchanged"] and not (tmp_path / "large.zip").exists()

@pytest.mark.parametrize("view", ["tree", "details"])
def test_creation_prefills_local_selection_and_context_directory(peare_gui_path, tmp_path, view):
    source = tmp_path / "source"
    source.mkdir()
    for name in ["first.txt", "second.txt"]:
        (source / name).write_text(name, encoding="ascii")
    report = run_creation(peare_gui_path, tmp_path, {
        "view": view, "prefill": ["first.txt", "second.txt"], "destination": str(tmp_path / "cancelled.zip"),
    }, source=source)
    assert report["initial"]["sources"] == report["final"]["sources"] == 2
    assert Path(report["initial"]["destination"]) == source / "Archive.zip"
    assert report["source_unchanged"] and not (tmp_path / "cancelled.zip").exists()

@pytest.mark.parametrize("case", ["create", "bad-name", "writer-error", "cancel"])
def test_creation_worker_names_errors_and_cancellation(peare_gui_path, peare_lib, tmp_path, case):
    source = tmp_path / "input.txt"
    second = tmp_path / "second.txt"
    source.write_text("original source payload", encoding="ascii")
    second.write_text("second source payload", encoding="ascii")
    destination = tmp_path / "output.zip"
    before = {path: hashlib.sha256(path.read_bytes()).digest() for path in [source, second, ARCHIVE]}
    report = run_creation(peare_gui_path, tmp_path, {
        "sources": [str(source), str(second)], "destination": str(destination),
        "variant": "jpeg" if case == "writer-error" else "store",
        "names": ["" if case == "bad-name" else "renamed.txt", "folder/second.txt"],
        "create": case != "cancel",
    })
    assert report["progress_dialogs"] == 0
    if case in {"create", "writer-error"}:
        assert report["uses_worker"] and report["interactive_priority"] and report["gui_heartbeats"] > 0
    if case == "create":
        assert not report["error"] and Path(report["source"]) == destination
        with zipfile.ZipFile(destination) as archive:
            assert archive.read("renamed.txt") == source.read_bytes()
            assert archive.read("folder/second.txt") == second.read_bytes()
        with peare_lib.open_file(str(destination)) as opener:
            files = {row["path"]: row for row in opener.normalized_tree() if row["sha256"]}
        assert set(files) == {"renamed.txt", "folder/second.txt"}
        assert files["renamed.txt"]["sha256"] == hashlib.sha256(source.read_bytes()).hexdigest()
        assert files["folder/second.txt"]["sha256"] == hashlib.sha256(second.read_bytes()).hexdigest()
    else:
        assert report["source_unchanged"] and not destination.exists()
        assert bool(report["error"]) == (case == "writer-error")
    assert before == {path: hashlib.sha256(path.read_bytes()).digest() for path in before}
