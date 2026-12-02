import ctypes as C
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tarfile
import io
import zipfile
from pathlib import Path

import pytest

from test_writer import (writer_lib, _HANDLE, _WriterInputFile, _WriterCreateOptions, _WriterVariant,
                         _seven_zip_executable, _ar_members, _deb_tar_payload, _tar_members,
                         _external_oracles_enabled, _assert_windows_vhdx_oracle)
from test_writer_creation_security import creation_formats, creation_variants, SEED
from test_writer_empty_creation import EMPTY_FORMATS, decoded_tar_payload, check_rpm_payload
from test_gui_creation import run_creation, ROOT
from test_gui_selection import run_selection

FOLDER_FORMATS = [value for value in EMPTY_FORMATS if value not in {"ar", "wad", "quake-pak"}]
PROGRESS = C.CFUNCTYPE(C.c_int, C.c_void_p, C.c_int, C.c_char_p, C.c_size_t, C.c_size_t)

def source_tree(tmp_path, name="ROOT"):
    root = tmp_path / name
    (root / "EMPTY").mkdir(parents=True)
    (root / "INNER").mkdir()
    (root / "FILE.TXT").write_bytes(b"root payload\n")
    (root / "INNER/FILE.TXT").write_bytes(b"nested payload\n")
    return root

def batch(library, writer, output, sources, options=None, callback=None):
    function = library.peare_writer_add_paths_to_ex
    function.argtypes = [_HANDLE, C.c_char_p, C.POINTER(_WriterCreateOptions), C.c_size_t,
                         C.POINTER(_WriterInputFile), C.c_size_t, PROGRESS, C.c_void_p]
    function.restype = C.c_int
    entries = (_WriterInputFile * len(sources))(*[_WriterInputFile(str(path).encode(), name.encode()) for path, name in sources])
    progress = PROGRESS(callback) if callback else PROGRESS()
    return function(writer, str(output).encode(), C.byref(options) if options else None, 0,
                    entries, len(entries), progress, None)

def check_disk_folder_payloads(library, output, format_id, filesystem, tmp_path):
    directory = os.environ.get("PEARE_SLEUTHKIT_BIN")
    if not _external_oracles_enabled() or not directory:
        return False
    tool = Path(directory) / "tsk_recover.exe"
    if not tool.is_file():
        return False
    query = library.peare_writer_get_update_target_disk_offset
    query.argtypes = [C.c_char_p, C.c_size_t, C.POINTER(C.c_uint64)]
    query.restype = C.c_int
    offset = C.c_uint64()
    assert query(str(output).encode(), 0, C.byref(offset)) == 0 and offset.value % 512 == 0
    arguments = ["-i", format_id if format_id != "raw-disk" else "raw", "-f", filesystem.decode(),
                 "-o", str(offset.value // 512)]
    listed = subprocess.run([str(tool.with_name("fls.exe")), "-r", "-p", *arguments, str(output)],
                            capture_output=True, timeout=60, check=False)
    assert listed.returncode == 0 and b"ROOT/EMPTY" in listed.stdout, (listed.stdout, listed.stderr)
    recovered = tmp_path / "independent-recovered"
    extracted = subprocess.run([str(tool), "-a", *arguments, str(output), str(recovered)],
                               capture_output=True, timeout=120, check=False)
    assert extracted.returncode == 0, (extracted.stdout, extracted.stderr)
    assert (recovered / "ROOT/FILE.TXT").read_bytes() == b"root payload\n"
    assert (recovered / "ROOT/INNER/FILE.TXT").read_bytes() == b"nested payload\n"
    return True

@pytest.mark.parametrize("format_id", FOLDER_FORMATS)
def test_folder_batch_creates_directories_and_payloads(writer_lib, peare_lib, tmp_path, format_id):
    root = source_tree(tmp_path)
    before = {path.relative_to(root).as_posix(): path.read_bytes() for path in root.rglob("*") if path.is_file()}
    descriptor = next(value for value in creation_formats(writer_lib) if value.id.decode() == format_id)
    variant = next(creation_variants(writer_lib, descriptor.id))
    filesystem = _WriterVariant()
    count = writer_lib.peare_writer_create_filesystem_count(descriptor.id)
    if count:
        assert writer_lib.peare_writer_get_create_filesystem(descriptor.id, 0, C.byref(filesystem)) == 0
    options = _WriterCreateOptions(descriptor.id, variant, filesystem.id if count else None)
    output = tmp_path / ("output." + descriptor.extension.decode())
    events = []
    writer = _HANDLE()
    assert writer_lib.peare_writer_create(C.byref(writer)) == 0
    try:
        status = batch(writer_lib, writer, output, [(root, "ROOT")], options,
                       lambda _, phase, name, done, total: events.append((phase, name, done, total)) or 1)
        assert status == 0, writer_lib.peare_writer_last_error(writer)
    finally:
        writer_lib.peare_writer_destroy(writer)
    assert {event[0] for event in events} == {0, 1, 2}
    assert events[-1][2:] == (5, 5)
    with peare_lib.open_file(str(output)) as opened:
        rows = opened.normalized_tree()
    for relative, payload in before.items():
        name = "ROOT/" + relative
        assert any(row["path"].endswith(name) and row["sha256"] == hashlib.sha256(payload).hexdigest() for row in rows)
    assert any(row["path"].rstrip("/").endswith("ROOT/EMPTY") for row in rows)
    if format_id == "zip":
        with zipfile.ZipFile(output) as archive:
            assert "ROOT/EMPTY/" in archive.namelist()
            assert archive.read("ROOT/INNER/FILE.TXT") == before["INNER/FILE.TXT"]
    elif format_id == "tar" or format_id.startswith("tar-"):
        decoded = decoded_tar_payload(output, format_id, _seven_zip_executable())
        if decoded is not None:
            with tarfile.open(fileobj=io.BytesIO(decoded), mode="r:") as archive:
                assert archive.getmember("ROOT/EMPTY").isdir()
                assert archive.extractfile("ROOT/FILE.TXT").read() == b"root payload\n"
    elif format_id == "deb":
        members = _ar_members(output)
        packed = next(data for name, data in members.items() if name.startswith("data.tar"))
        decoded = _deb_tar_payload(packed, variant.decode().split("+data-")[1])
        assert _tar_members(decoded) == {"ROOT/FILE.TXT": b"root payload\n", "ROOT/INNER/FILE.TXT": b"nested payload\n"}
    elif format_id == "rpm":
        check_rpm_payload(output, variant, {"ROOT": b"", "ROOT/EMPTY": b"", "ROOT/INNER": b"",
                                           "ROOT/FILE.TXT": b"root payload\n", "ROOT/INNER/FILE.TXT": b"nested payload\n"})
    elif format_id in {"raw-disk", "vhd", "vmdk"}:
        check_disk_folder_payloads(writer_lib, output, format_id, filesystem.id, tmp_path)
    elif format_id == "vhdx" and os.name == "nt" and _external_oracles_enabled():
        _assert_windows_vhdx_oracle(output)
    seven_zip = _seven_zip_executable()
    if seven_zip and format_id in {"cpio", "fat", "floppy", "xar", "iso", "rar", "7z", "wim"}:
        checked = subprocess.run([seven_zip, "t", str(output)], capture_output=True, timeout=60)
        assert checked.returncode == 0, checked.stderr
        extracted = subprocess.run([seven_zip, "x", "-so", str(output), "ROOT/INNER/FILE.TXT"], capture_output=True, timeout=60)
        assert extracted.returncode == 0 and extracted.stdout == b"nested payload\n", extracted.stderr
    assert {path.relative_to(root).as_posix(): path.read_bytes() for path in root.rglob("*") if path.is_file()} == before
    output.unlink()

@pytest.mark.parametrize("phase", [0, 1, 2])
@pytest.mark.parametrize("create", [False, True])
def test_folder_batch_cancel_preserves_output(writer_lib, tmp_path, phase, create):
    root = source_tree(tmp_path)
    output = tmp_path / "output.7z"
    shutil.copy2(SEED, output)
    before = output.read_bytes()
    writer = _HANDLE()
    assert writer_lib.peare_writer_create(C.byref(writer)) == 0
    try:
        options = _WriterCreateOptions(b"7z", b"store", None) if create else None
        status = batch(writer_lib, writer, output, [(root, "ROOT")], options,
                       lambda _, current, name, done, total: int(current != phase or (phase == 1 and done < 4)))
        assert status == 12, writer_lib.peare_writer_last_error(writer)
        assert output.read_bytes() == before
        assert writer_lib.peare_writer_update_begin(writer, str(output).encode()) == 0
        writer_lib.peare_writer_abort(writer)
    finally:
        writer_lib.peare_writer_destroy(writer)

@pytest.mark.parametrize("format_id", ["ar", "wad", "gzip", "ihex"])
def test_folder_batch_flat_format_does_not_drop_directories(writer_lib, tmp_path, format_id):
    root = source_tree(tmp_path)
    output = tmp_path / "output.bin"
    shutil.copy2(SEED, output)
    before = output.read_bytes()
    writer = _HANDLE()
    assert writer_lib.peare_writer_create(C.byref(writer)) == 0
    try:
        variant = next(creation_variants(writer_lib, format_id.encode()))
        options = _WriterCreateOptions(format_id.encode(), variant, None)
        assert batch(writer_lib, writer, output, [(root, "ROOT")], options) == 10
        assert output.read_bytes() == before
    finally:
        writer_lib.peare_writer_destroy(writer)

def test_folder_batch_rejects_output_in_source_and_duplicate_names(writer_lib, tmp_path):
    root = source_tree(tmp_path)
    writer = _HANDLE()
    assert writer_lib.peare_writer_create(C.byref(writer)) == 0
    try:
        options = _WriterCreateOptions(b"zip", b"store", None)
        inside = root / "output.zip"
        assert batch(writer_lib, writer, inside, [(root, "ROOT")], options) == 1
        assert not inside.exists()
        output = tmp_path / "output.zip"
        assert batch(writer_lib, writer, output, [(root, "ROOT"), (root, "ROOT")], options) == 7
        assert not output.exists()
    finally:
        writer_lib.peare_writer_destroy(writer)

def test_folder_batch_rejects_changed_sources_and_listing_errors(writer_lib, tmp_path):
    root = source_tree(tmp_path)
    output = tmp_path / "output.zip"
    shutil.copy2(SEED, output)
    before = output.read_bytes()
    writer = _HANDLE()
    assert writer_lib.peare_writer_create(C.byref(writer)) == 0
    try:
        changed = False
        def change(_, phase, name, done, total):
            nonlocal changed
            if phase == 1 and not changed:
                (root / "FILE.TXT").write_bytes(b"changed source payload\n")
                changed = True
            return 1
        options = _WriterCreateOptions(b"zip", b"store", None)
        assert batch(writer_lib, writer, output, [(root, "ROOT")], options, change) == 4
        assert output.read_bytes() == before
        empty = tmp_path / "VANISH"
        empty.mkdir()
        calls = 0
        def remove(_, phase, name, done, total):
            nonlocal calls
            if phase == 0 and name == b"VANISH":
                calls += 1
                if calls == 2:
                    empty.rmdir()
            return 1
        assert batch(writer_lib, writer, output, [(empty, "VANISH")], options, remove) == 4
        assert output.read_bytes() == before
    finally:
        writer_lib.peare_writer_destroy(writer)

def test_folder_batch_rejects_directory_links(writer_lib, tmp_path):
    root = source_tree(tmp_path)
    target = tmp_path / "OTHER"
    target.mkdir()
    (target / "KEEP.TXT").write_bytes(b"must not be followed\n")
    link = root / "LINK"
    if os.name == "nt":
        made = subprocess.run(["cmd", "/c", "mklink", "/J", str(link), str(target)], capture_output=True, timeout=30)
        assert made.returncode == 0, made.stderr
    else:
        link.symlink_to(target, target_is_directory=True)
    output = tmp_path / "output.zip"
    writer = _HANDLE()
    assert writer_lib.peare_writer_create(C.byref(writer)) == 0
    try:
        options = _WriterCreateOptions(b"zip", b"store", None)
        assert batch(writer_lib, writer, output, [(root, "ROOT")], options) == 1
        assert not output.exists() and (target / "KEEP.TXT").read_bytes() == b"must not be followed\n"
    finally:
        writer_lib.peare_writer_destroy(writer)

@pytest.mark.parametrize("phase", [None, 0, 1, 2])
def test_gui_folder_creation_and_worker_cancel(peare_gui_path, tmp_path, phase):
    root = source_tree(tmp_path)
    destination = tmp_path / "folder.zip"
    report = run_creation(peare_gui_path, tmp_path, {
        "format": "zip", "variant": "store", "sources": [str(root)], "destination": str(destination),
        "create": True, "dialog_width": 520, "cancel_phase": -1 if phase is None else phase,
    }, scale="1.5")
    assert report["final"]["valid"] and report["uses_worker"] and report["interactive_priority"]
    assert report["progress_dialogs"] == 0 and not report["error"]
    if phase is None:
        assert not report["cancelled"] and report["batch_phases"] == 7
        with zipfile.ZipFile(destination) as archive:
            assert archive.read("ROOT/INNER/FILE.TXT") == b"nested payload\n"
            assert archive.getinfo("ROOT/EMPTY/").is_dir()
    else:
        assert report["cancelled"] and report["source_unchanged"] and not destination.exists()

def test_gui_folder_options_reject_output_in_source(peare_gui_path, tmp_path):
    root = source_tree(tmp_path)
    report = run_creation(peare_gui_path, tmp_path, {
        "format": "zip", "sources": [str(root)], "destination": str(root / "nested.zip"), "create": True,
    })
    assert not report["final"]["valid"] and "inside an input folder" in report["final"]["status"]
    assert not (root / "nested.zip").exists()

@pytest.mark.parametrize("format_id", ["ar", "wad", "gzip", "ihex"])
def test_gui_folder_options_reject_flat_format(peare_gui_path, tmp_path, format_id):
    root = source_tree(tmp_path)
    output = tmp_path / "flat.bin"
    report = run_creation(peare_gui_path, tmp_path, {
        "format": format_id, "sources": [str(root)], "destination": str(output), "create": True,
    })
    assert not report["final"]["valid"] and "cannot store folders" in report["final"]["status"]
    assert not report["final"]["folder_input_enabled"] and not report["uses_worker"] and not output.exists()

@pytest.mark.parametrize("view", ["tree", "details"])
def test_gui_folder_prefill_from_local_selection(peare_gui_path, tmp_path, view):
    root = source_tree(tmp_path)
    output = tmp_path / "prefilled.zip"
    report = run_creation(peare_gui_path, tmp_path, {
        "format": "zip", "view": view, "prefill": [root.name], "destination": str(output), "create": True,
    }, source=tmp_path)
    assert report["initial"]["sources"] == 1 and report["final"]["folder_input_enabled"]
    assert report["uses_worker"] and not report["error"]
    with zipfile.ZipFile(output) as archive:
        assert archive.read("ROOT/FILE.TXT") == b"root payload\n"
        assert archive.getinfo("ROOT/EMPTY/").is_dir()

def test_gui_folder_drop_uses_hit_destination(peare_gui_path, tmp_path):
    original = ROOT / "tests/formats/floppy/fixtures/FD14-Floppy.zip"
    output = tmp_path / "copy.zip"
    shutil.copy2(original, output)
    before = original.read_bytes()
    folder = source_tree(tmp_path)
    report = run_selection(peare_gui_path, tmp_path, {
        "paths": ["720k/x86BOOT.img/freedos/bin/attrib.com"], "operation": "drop_file",
        "drop_source": str(folder), "drop_target": "720k",
    }, output)
    assert report["completed"] and not report["error"]
    with zipfile.ZipFile(output) as archive, zipfile.ZipFile(original) as reference:
        assert archive.read("720k/ROOT/INNER/FILE.TXT") == b"nested payload\n"
        assert archive.getinfo("720k/ROOT/EMPTY/").is_dir()
        for entry in reference.namelist():
            assert archive.read(entry) == reference.read(entry)
    assert original.read_bytes() == before

@pytest.mark.parametrize("view", ["tree", "details"])
def test_gui_folder_creation_and_addition_persistent(writer_lib, peare_lib, peare_gui_path, tmp_path, view):
    root = source_tree(tmp_path)
    more = source_tree(tmp_path, "MORE")
    (more / "FILE.TXT").write_bytes(b"added folder payload\n")
    (more / "INNER/FILE.TXT").write_bytes(b"added nested payload\n")
    sources_before = {path: path.read_bytes() for folder in [root, more] for path in folder.rglob("*") if path.is_file()}
    operations = []
    outputs = []
    for descriptor in creation_formats(writer_lib):
        if descriptor.id.decode() not in FOLDER_FORMATS:
            continue
        variant = next(creation_variants(writer_lib, descriptor.id))
        output = tmp_path / ("output-" + descriptor.id.decode() + "." + descriptor.extension.decode())
        outputs.append(output)
        create = {"type": "create_container", "format": descriptor.id.decode(), "variant": variant.decode(),
                  "destination": str(output), "sources": [str(root)]}
        if writer_lib.peare_writer_create_filesystem_count(descriptor.id):
            filesystem = _WriterVariant()
            assert writer_lib.peare_writer_get_create_filesystem(descriptor.id, 0, C.byref(filesystem)) == 0
            create["filesystem"] = filesystem.id.decode()
        operations.extend([create, {"type": "add_files", "destination": "", "sources": [str(more)]}])
    scenario = tmp_path / "matrix.json"
    scenario.write_text(json.dumps({"view": view, "target_index": 0, "operations": operations}), encoding="utf-8")
    output_dir = tmp_path / "gui"
    result = subprocess.run([sys.executable, str(ROOT / "tests/run_gui_writer_tests.py"),
                             "--exe", str(peare_gui_path), "--image", str(SEED), "--scenario", str(scenario),
                             "--output-dir", str(output_dir), "--timeout", "900"],
                            capture_output=True, text=True, timeout=920, check=False)
    assert result.returncode == 0, result.stdout + result.stderr
    report = json.loads((output_dir / "writer-test-report.json").read_text(encoding="utf-8"))
    assert report["stage"] == "complete" and len(report["operations"]) == len(operations)
    assert all(row["passed"] for row in report["operations"])
    assert all(row["uses_worker"] and row["batch_phases"] == 7 and row["icons_paused"]
               for row in report["operations"] if row["type"] == "add_files")
    memory = json.loads((output_dir / "writer-test-memory.json").read_text(encoding="utf-8"))
    assert len(memory["samples"]) >= 2 and memory["peak"]
    for output in outputs:
        with peare_lib.open_file(str(output)) as opened:
            rows = opened.normalized_tree()
        for name, payload in [("ROOT/FILE.TXT", b"root payload\n"), ("ROOT/INNER/FILE.TXT", b"nested payload\n"),
                              ("MORE/FILE.TXT", b"added folder payload\n"), ("MORE/INNER/FILE.TXT", b"added nested payload\n")]:
            assert any(row["path"].endswith(name) and row["sha256"] == hashlib.sha256(payload).hexdigest() for row in rows)
        assert any(row["path"].rstrip("/").endswith("MORE/EMPTY") for row in rows)
    assert all(path.read_bytes() == contents for path, contents in sources_before.items())
