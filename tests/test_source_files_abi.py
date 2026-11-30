import ctypes as C
import hashlib
import os
import shutil
import struct
import subprocess
from pathlib import Path

import pytest

from peare_opener import _Blob, _HANDLE
from test_callback_source_abi import CallbackSource, _find_resource
from test_tibx_abi import _open_source_with_password
from test_gui_creation import run_creation
from test_gui_archive_test import _directory_junction
from test_gui_selection import run_selection
from test_writer import _seven_zip_executable

ROOT = Path(__file__).resolve().parents[1]
ARCHIVE = ROOT / "tests/formats/7z/fixtures/explicit-directories.7z"


def source_files(opener):
    library = opener._L
    count_query = library.peare_opener_get_source_file_count
    count_query.argtypes = [_HANDLE, C.POINTER(C.c_size_t)]
    count_query.restype = C.c_int
    path_query = library.peare_opener_get_source_file_path
    path_query.argtypes = [_HANDLE, C.c_size_t, C.POINTER(_Blob)]
    path_query.restype = C.c_int
    count = C.c_size_t()
    assert count_query(opener._h, C.byref(count)) == 0
    paths = []
    for index in range(count.value):
        path = _Blob()
        assert path_query(opener._h, index, C.byref(path)) == 0
        try:
            paths.append(Path(path.to_bytes().decode("utf-8")).resolve())
        finally:
            library.peare_blob_free(C.byref(path))
    invalid = _Blob(C.c_void_p(1), 123)
    assert path_query(opener._h, count.value, C.byref(invalid)) != 0
    assert not invalid.bytes and invalid.length == 0
    assert len(paths) == len(set(paths))
    return set(paths)


def test_source_file_queries_clear_outputs_on_invalid_or_closed_handles(peare_lib):
    library = peare_lib._lib
    count_query = library.peare_opener_get_source_file_count
    count_query.argtypes = [_HANDLE, C.POINTER(C.c_size_t)]
    count_query.restype = C.c_int
    path_query = library.peare_opener_get_source_file_path
    path_query.argtypes = [_HANDLE, C.c_size_t, C.POINTER(_Blob)]
    path_query.restype = C.c_int
    handle = _HANDLE()
    assert library.peare_opener_create(C.byref(handle)) == 0
    try:
        for candidate in [None, handle]:
            count = C.c_size_t(123)
            assert count_query(candidate, C.byref(count)) != 0 and count.value == 0
            path = _Blob(C.c_void_p(1), 123)
            assert path_query(candidate, 0, C.byref(path)) != 0 and not path.bytes and path.length == 0
        assert count_query(handle, None) != 0 and path_query(handle, 0, None) != 0
    finally:
        library.peare_opener_destroy(handle)


@pytest.mark.parametrize("folder,name,companions", [
    ("7z", "explicit-directories.7z", []),
    ("rar4", "rar4-explicit-directories.rar", []),
    ("rar5", "rar5-explicit-directories.rar", []),
    ("wim", "wim-small.swm", ["wim-small2.swm"]),
    ("wim", "wim-small2.swm", ["wim-small.swm"]),
    ("wim", "test.swm", ["test2.swm"]),
])
def test_source_files_tracked_sets(peare_lib, tmp_path, folder, name, companions):
    files = [ROOT / "tests/formats" / folder / "fixtures" / item for item in [name] + companions]
    before = {path: hashlib.sha256(path.read_bytes()).digest() for path in files}
    for path in files:
        shutil.copy2(path, tmp_path / path.name)
    with peare_lib.open_file(str(tmp_path / name)) as opener:
        assert source_files(opener) == {path.resolve() for path in tmp_path.iterdir()}
    assert all(hashlib.sha256(path.read_bytes()).digest() == value for path, value in before.items())


def test_callback_name_does_not_claim_a_physical_file(peare_lib):
    source = CallbackSource(peare_lib, ARCHIVE, name=str(ARCHIVE))
    opener = None
    try:
        status, opener = _open_source_with_password(peare_lib, source.handle, None)
        assert status == 0
        before = source.calls
        assert source_files(opener) == set()
        assert source.calls == before
    finally:
        if opener:
            opener.close()
        peare_lib._lib.peare_source_destroy(source.handle)
    assert source.released == 1


@pytest.mark.parametrize("relative,required", [
    ("trueimage11-split/MyBackup1.tib", ["MyBackup1.tib", "MyBackup2.tib", "MyBackup3.tib"]),
    ("t1_chain_diff.tibx", ["t1_chain_diff.tibx", "t1_chain_diff-0001.tibx"]),
    ("acronis15-created/d4-forced-20261117/Vault/d4-forced.tib",
     ["d4-forced.tib", "unified_data.ds.0", "unified_data.ds.0.szh"]),
    ("acronis15-created/dedup-20261116/Vault/sample.tib",
     ["sample.tib", "unified_data.ds.0", "unified_data.ds.0.szh"]),
])
def test_authentic_acronis_source_files(peare_lib, relative, required):
    directory = os.environ.get("PEARE_ACRONIS_SAMPLES")
    sample = Path(directory or "") / relative
    if not directory or not sample.is_file():
        pytest.skip("Set PEARE_ACRONIS_SAMPLES to the independent sample directory")
    before = sample.stat()
    with peare_lib.open_file(str(sample)) as opener:
        paths = source_files(opener)
        names = {path.name for path in paths}
        assert set(required) <= names
        assert not any(name.endswith((".atr", ".lck")) for name in names)
    after = sample.stat()
    assert (before.st_size, before.st_mtime_ns) == (after.st_size, after.st_mtime_ns)


def test_nested_source_retains_physical_paths_after_parent_close(peare_lib):
    archive = ROOT / "tests/formats/floppy/fixtures/FD14-Floppy.zip"
    opener = peare_lib.open_file(str(archive))
    resource = nested = _HANDLE()
    child = None
    try:
        resource, _ = _find_resource(opener, "x86BOOT.img")
        assert opener._L.peare_resource_get_source(resource, C.byref(nested)) == 0
        opener.close()
        status, child = _open_source_with_password(peare_lib, nested, None)
        assert status == 0
        assert source_files(child) == {archive.resolve()}
    finally:
        if child:
            child.close()
        opener.close()
        if nested:
            opener._L.peare_source_destroy(nested)
        if resource:
            opener._L.peare_resource_destroy(resource)


@pytest.mark.parametrize("view", ["tree", "details"])
def test_creation_cannot_replace_other_wim_part(peare_gui_path, tmp_path, view):
    original = ROOT / "tests/formats/wim/fixtures"
    parts = [tmp_path / name for name in ["wim-small.swm", "wim-small2.swm"]]
    for part in parts:
        shutil.copy2(original / part.name, part)
    before = {part: part.read_bytes() for part in parts}
    output = tmp_path / "new.zip"
    report = run_creation(peare_gui_path, tmp_path, {
        "format": "zip", "view": view, "sources": [str(ROOT / "README.md")],
        "destination": str(output), "targets": [str(part) for part in parts] + [str(output)],
    }, source=parts[0])
    assert [row["valid"] for row in report["targets"]] == [False, False, True]
    assert all("open source file" in row["status"] for row in report["targets"][:2])
    assert all(part.read_bytes() == payload for part, payload in before.items())
    assert not output.exists()


@pytest.mark.parametrize("view", ["tree", "details"])
def test_split_7z_extraction_cannot_replace_source_volume(peare_lib, peare_gui_path, tmp_path, view):
    seven_zip = _seven_zip_executable()
    if not seven_zip:
        pytest.skip("Independent 7-Zip is required for the split archive sample")
    inputs = tmp_path / "inputs"
    inputs.mkdir()
    payload = inputs / "bundle.7z.002"
    payload.write_bytes(b"independent payload must not replace a source volume\n" * 200)
    output = tmp_path / "bundle.7z"
    made = subprocess.run([seven_zip, "a", "-t7z", "-mx=0", "-v2k", str(output), payload.name],
                          cwd=inputs, capture_output=True, timeout=60, check=False)
    assert made.returncode == 0, made.stderr
    parts = sorted(tmp_path.glob("bundle.7z.*"))
    assert len(parts) > 1
    before = {part: part.read_bytes() for part in parts}
    with peare_lib.open_file(str(parts[0])) as opener:
        assert source_files(opener) == {part.resolve() for part in parts}
    report = run_selection(peare_gui_path, tmp_path, {
        "view": view, "paths": [payload.name], "destination": str(tmp_path),
        "conflict": 2, "preserve_paths": False,
    }, parts[0])
    assert report["extracted"] == 0 and report["failed"] == 1
    assert any("source archive" in row.get("error", "") for row in report["files"])
    assert all(part.read_bytes() == contents for part, contents in before.items())


@pytest.mark.parametrize("view", ["tree", "details"])
@pytest.mark.parametrize("destination", ["source", "alias", "other", "new"])
def test_local_converted_export_protects_its_input(peare_gui_path, tmp_path, view, destination):
    original = ROOT / "resources/peare.png"
    source = tmp_path / "source.png"
    shutil.copy2(original, source)
    other = tmp_path / "other.png"
    shutil.copy2(original, other)
    target = {"source": source, "alias": tmp_path / "nested" / ".." / source.name,
              "other": other, "new": tmp_path / "converted.png"}[destination]
    (tmp_path / "nested").mkdir()
    before = source.read_bytes()
    report = run_selection(peare_gui_path, tmp_path, {
        "operation": "converted_target", "view": view, "paths": [source.name],
        "destination": str(target),
    }, tmp_path)
    assert report["written"] == (destination in {"other", "new"}), report
    if destination in {"source", "alias"}:
        assert "source file" in report["error"]
    else:
        assert not report["error"]
        payload = target.read_bytes()
        assert payload.startswith(b"\x89PNG\r\n\x1a\n")
        assert struct.unpack(">II", payload[16:24]) == struct.unpack(">II", before[16:24])
    assert source.read_bytes() == before == original.read_bytes()


@pytest.mark.skipif(os.name != "nt", reason="Windows directory junction")
@pytest.mark.parametrize("view", ["tree", "details"])
def test_converted_export_does_not_follow_output_junction(peare_gui_path, tmp_path, view):
    inputs = tmp_path / "inputs"
    inputs.mkdir()
    source = inputs / "source.png"
    original = ROOT / "resources/peare.png"
    shutil.copy2(original, source)
    outside = tmp_path / "outside"
    outside.mkdir()
    sentinel = outside / "converted.png"
    sentinel.write_bytes(b"untouched")
    link = tmp_path / "export"
    _directory_junction(link, outside)
    try:
        report = run_selection(peare_gui_path, tmp_path, {
            "operation": "converted_target", "view": view, "paths": [source.name],
            "destination": str(link / sentinel.name),
        }, inputs)
        assert not report["written"] and "link" in report["error"].lower()
        assert source.read_bytes() == original.read_bytes()
        assert list(outside.iterdir()) == [sentinel] and sentinel.read_bytes() == b"untouched"
    finally:
        link.rmdir()


@pytest.mark.parametrize("view", ["tree", "details"])
@pytest.mark.parametrize("destination", ["first", "second", "new"])
def test_split_7z_converted_export_protects_all_parts(peare_gui_path, tmp_path, view, destination):
    tool = _seven_zip_executable()
    if not tool:
        pytest.skip("Independent 7-Zip is required for the split archive sample")
    inputs = tmp_path / "inputs"
    inputs.mkdir()
    original = ROOT / "resources/peare.png"
    shutil.copy2(original, inputs / "preview.png")
    (inputs / "padding.txt").write_bytes(b"split archive payload\n" * 4096)
    made = subprocess.run([tool, "a", "-t7z", "-mx=0", "-v64k", str(tmp_path / "preview.7z"), "."],
                          cwd=inputs, capture_output=True, timeout=60, check=False)
    assert made.returncode == 0, made.stderr
    parts = sorted(tmp_path.glob("preview.7z.*"))
    assert len(parts) > 1
    before = {part: part.read_bytes() for part in parts}
    target = {"first": parts[0], "second": parts[1], "new": tmp_path / "converted.png"}[destination]
    report = run_selection(peare_gui_path, tmp_path, {
        "operation": "converted_target", "view": view, "paths": ["preview.png"],
        "destination": str(target),
    }, parts[0])
    assert report["written"] == (destination == "new"), report
    if destination == "new":
        assert not report["error"]
        payload = target.read_bytes()
        assert payload.startswith(b"\x89PNG\r\n\x1a\n")
        assert struct.unpack(">II", payload[16:24]) == struct.unpack(">II", original.read_bytes()[16:24])
    else:
        assert "source file" in report["error"]
    assert all(part.read_bytes() == contents for part, contents in before.items())
