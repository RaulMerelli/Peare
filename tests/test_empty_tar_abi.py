import ctypes as C
import hashlib
import shutil
import subprocess

import pytest

from test_callback_source_abi import CallbackSource, _find_resource
from test_writer import writer_lib, _HANDLE, _external_tool, _seven_zip_executable

def make_empty_tar(tmp_path, blocking=None):
    tool = _external_tool("bsdtar.exe", "bsdtar", "tar.exe", "tar")
    if not tool:
        pytest.skip("An independent tar executable is required")
    names = tmp_path / "empty-file-list.txt"
    names.touch()
    archive = tmp_path / "independent.tar"
    options = ["-b", str(blocking)] if blocking else []
    created = subprocess.run([tool, *options, "-cf", str(archive), "-T", str(names)], capture_output=True, timeout=30, check=False)
    assert created.returncode == 0, created.stderr
    return tool, archive

def assert_empty(opened):
    assert opened is not None
    with opened:
        assert opened.container_format() == "TAR"
        count = C.c_size_t()
        assert opened._L.peare_opener_get_folder_count(opened._h, C.byref(count)) == 0
        for index in range(count.value):
            resources = C.c_size_t()
            assert opened._L.peare_opener_get_resource_count(opened._h, index, C.byref(resources)) == 0
            assert resources.value == 0

@pytest.mark.parametrize("blocking", [None, 64])
def test_independent_empty_tar_file_callback_and_name_hint(peare_lib, tmp_path, blocking):
    _, archive = make_empty_tar(tmp_path, blocking)
    before = hashlib.sha256(archive.read_bytes()).digest()
    assert_empty(peare_lib.open_file(str(archive)))
    source = CallbackSource(peare_lib, archive)
    try:
        assert_empty(peare_lib._open_source(source.handle))
    finally:
        peare_lib._lib.peare_source_destroy(source.handle)
    assert source.released == 1
    for name in ["unknown.payload", "empty.tar"]:
        source = CallbackSource(peare_lib, archive, mode="error" if name.endswith("tar") else None, name=name)
        try:
            opened = peare_lib._open_source(source.handle)
            if opened is not None:
                opened.close()
            assert opened is None
        finally:
            peare_lib._lib.peare_source_destroy(source.handle)
        assert source.released == 1
    assert hashlib.sha256(archive.read_bytes()).digest() == before

def test_independent_empty_tar_in_zip_through_nested_source(peare_lib, tmp_path):
    _, archive = make_empty_tar(tmp_path)
    seven_zip = _seven_zip_executable()
    if not seven_zip:
        pytest.skip("An independent 7-Zip executable is required")
    package = tmp_path / "nested.zip"
    created = subprocess.run([seven_zip, "a", "-tzip", str(package), archive.name], cwd=tmp_path,
                             capture_output=True, timeout=30, check=False)
    assert created.returncode == 0, created.stderr
    with peare_lib.open_file(str(package)) as parent:
        resource, _ = _find_resource(parent, archive.name)
        source = _HANDLE()
        try:
            assert parent._L.peare_resource_get_source(resource, C.byref(source)) == 0
            assert_empty(peare_lib._open_source(source))
        finally:
            if source:
                parent._L.peare_source_destroy(source)
            parent._L.peare_resource_destroy(resource)

@pytest.mark.parametrize("blocking", [None, 64])
def test_independent_empty_tar_add_and_delete_back_to_empty(writer_lib, peare_lib, tmp_path, blocking):
    tool, sample = make_empty_tar(tmp_path, blocking)
    before = sample.read_bytes()
    archive = tmp_path / "updated.tar"
    shutil.copy2(sample, archive)
    payload = tmp_path / "payload.txt"
    payload.write_bytes(b"empty archive update payload\n")
    writer = _HANDLE()
    assert writer_lib.peare_writer_create(C.byref(writer)) == 0
    try:
        assert writer_lib.peare_writer_update_begin(writer, str(archive).encode()) == 0
        assert writer_lib.peare_writer_create_file(writer, str(payload).encode(), b"entry.txt") == 0
        assert writer_lib.peare_writer_update_finish(writer) == 0
        with peare_lib.open_file(str(archive)) as opened:
            assert opened.read_member_bytes("entry.txt") == payload.read_bytes()
        assert writer_lib.peare_writer_update_begin(writer, str(archive).encode()) == 0
        assert writer_lib.peare_writer_delete_entry(writer, b"entry.txt", 0) == 0
        assert writer_lib.peare_writer_update_finish(writer) == 0
    finally:
        writer_lib.peare_writer_destroy(writer)
    assert_empty(peare_lib.open_file(str(archive)))
    checked = subprocess.run([tool, "-tf", str(archive)], capture_output=True, timeout=30, check=False)
    assert checked.returncode == 0 and not checked.stdout.strip()
    assert sample.read_bytes() == before
