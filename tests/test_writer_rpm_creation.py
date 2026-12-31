import ctypes as C
import hashlib
import shutil
import stat
import subprocess

import pytest

from test_writer import (writer_lib, _HANDLE, _rpm_header, _rpm_header_tags,
                         _rpm_string_array, _external_tool)
from test_writer_empty_creation import check_rpm_payload

CODECS = [b"none", b"gzip", b"bzip2", b"xz", b"zstd", b"lzma"]

def assert_rpm_metadata(output, codec, expected, directory_paths):
    cpio = check_rpm_payload(output, codec, expected)
    data = output.read_bytes()
    _, end = _rpm_header(data, 96)
    offset = (end + 7) & ~7
    tags = _rpm_header_tags(data, offset)
    names = _rpm_string_array(data, offset, 1117)
    directories = _rpm_string_array(data, offset, 1118)
    paths = [(directories[index] + name).decode().lstrip("/") for index, name in zip(tags[1116], names)]
    digests = _rpm_string_array(data, offset, 1035)
    modes = tags[1030]
    sizes = tags[1028]
    assert len(paths) == len(digests) == len(modes) == len(sizes) == len(expected)
    for path, digest, mode, size in zip(paths, digests, modes, sizes):
        directory = path in directory_paths
        assert stat.S_IFMT(mode) == (stat.S_IFDIR if directory else stat.S_IFREG)
        assert size == len(expected[path])
        assert digest == (b"" if directory else hashlib.md5(expected[path]).hexdigest().encode())
    tar = _external_tool("bsdtar.exe", "bsdtar", "tar.exe", "tar")
    if tar:
        archive = output.with_suffix(".cpio")
        archive.write_bytes(cpio)
        extracted = output.parent / "external-cpio"
        extracted.mkdir()
        try:
            result = subprocess.run([tar, "-xf", str(archive), "-C", str(extracted)],
                                    capture_output=True, timeout=60, check=False)
            assert result.returncode == 0, result.stderr
            for path, payload in expected.items():
                target = extracted / path
                if path in directory_paths:
                    assert target.is_dir()
                else:
                    assert target.is_file() and target.read_bytes() == payload
        finally:
            shutil.rmtree(extracted)
            archive.unlink()

@pytest.mark.parametrize("codec", CODECS)
@pytest.mark.parametrize("files", [False, True])
def test_rpm_create_directories_and_regular_file_metadata(writer_lib, peare_lib, tmp_path, codec, files):
    source = tmp_path / "source.txt"
    source.write_bytes(b"RPM directory creation payload\n")
    output = tmp_path / "directories.rpm"
    before = source.read_bytes()
    writer = _HANDLE()
    assert writer_lib.peare_writer_create(C.byref(writer)) == 0
    expected = {"usr": b"", "usr/share": b"", "usr/share/empty": b"", "empty-root": b""}
    try:
        assert writer_lib.peare_writer_create_begin_variant(writer, b"rpm", codec, str(output).encode()) == 0
        if files:
            assert writer_lib.peare_writer_create_file(writer, str(source).encode(), b"usr/share/file.txt") == 0
            assert writer_lib.peare_writer_create_empty_file(writer, b"empty.txt") == 0
            expected.update({"usr/share/file.txt": before, "empty.txt": b""})
        for directory in [b"usr", b"usr/share", b"usr/share/empty", b"empty-root"]:
            status = writer_lib.peare_writer_create_directory(writer, directory)
            assert status == 0, writer_lib.peare_writer_last_error(writer)
        assert writer_lib.peare_writer_finish(writer) == 0, writer_lib.peare_writer_last_error(writer)
    finally:
        writer_lib.peare_writer_destroy(writer)
    assert source.read_bytes() == before
    directory_paths = {"usr", "usr/share", "usr/share/empty", "empty-root"}
    assert_rpm_metadata(output, codec, expected, directory_paths)
    with peare_lib.open_file(str(output)) as opened:
        rows = opened.normalized_tree()
        paths = {row["path"].rstrip("/") for row in rows}
        # Nonempty parents may be represented by the leaf's folder path.
        leaves = {path for path in expected
                  if not any(other.startswith(path + "/") for other in expected)}
        assert leaves <= paths <= set(expected)
        if files:
            assert any(row["sha256"] == hashlib.sha256(before).hexdigest() for row in rows)
    replacement = tmp_path / "replacement.txt"
    replacement.write_bytes(b"RPM CUD replacement payload\n")
    writer = _HANDLE()
    assert writer_lib.peare_writer_create(C.byref(writer)) == 0
    try:
        assert writer_lib.peare_writer_update_begin(writer, str(output).encode()) == 0
        assert writer_lib.peare_writer_create_file(writer, str(source).encode(), b"usr/share/empty/added.txt") == 0
        assert writer_lib.peare_writer_rename_entry(writer, b"usr/share/empty", b"usr/share/renamed") == 0
        assert writer_lib.peare_writer_replace_file(writer, str(replacement).encode(), b"usr/share/renamed/added.txt") == 0
        assert writer_lib.peare_writer_update_finish(writer) == 0, writer_lib.peare_writer_last_error(writer)
        expected["usr/share/renamed"] = expected.pop("usr/share/empty")
        expected["usr/share/renamed/added.txt"] = replacement.read_bytes()
        directory_paths.remove("usr/share/empty")
        directory_paths.add("usr/share/renamed")
        assert_rpm_metadata(output, codec, expected, directory_paths)
        assert writer_lib.peare_writer_update_begin(writer, str(output).encode()) == 0
        assert writer_lib.peare_writer_delete_entry(writer, b"usr", 1) == 0
        if files:
            assert writer_lib.peare_writer_delete_entry(writer, b"empty.txt", 0) == 0
        assert writer_lib.peare_writer_rename_entry(writer, b"empty-root", b"kept-dir") == 0
        assert writer_lib.peare_writer_create_empty_file(writer, b"kept.txt") == 0
        assert writer_lib.peare_writer_update_finish(writer) == 0
    finally:
        writer_lib.peare_writer_destroy(writer)
    assert_rpm_metadata(output, codec, {"kept-dir": b"", "kept.txt": b""}, {"kept-dir"})
    assert source.read_bytes() == before

@pytest.mark.parametrize("codec", CODECS)
@pytest.mark.parametrize("first,first_directory,second,directory", [
    (b"same", False, b"same", True),
    (b"same", True, b"same", False),
    (b"parent", False, b"parent/child", True),
    (b"parent/child", False, b"parent", False),
    (b"parent/child", True, b"parent", False),
    (b"parent", True, b"parent", True),
])
def test_rpm_creation_path_conflicts_preserve_existing_destination(writer_lib, tmp_path, codec, first, first_directory, second, directory):
    source = tmp_path / "source.txt"
    source.write_bytes(b"existing source bytes\n")
    output = tmp_path / "existing.rpm"
    output.write_bytes(b"existing destination bytes\n")
    before = output.read_bytes()
    writer = _HANDLE()
    assert writer_lib.peare_writer_create(C.byref(writer)) == 0
    try:
        assert writer_lib.peare_writer_create_begin_variant(writer, b"rpm", codec, str(output).encode()) == 0
        status = (writer_lib.peare_writer_create_directory(writer, first) if first_directory else
                  writer_lib.peare_writer_create_file(writer, str(source).encode(), first))
        assert status == 0
        status = (writer_lib.peare_writer_create_directory(writer, second) if directory else
                  writer_lib.peare_writer_create_file(writer, str(source).encode(), second))
        assert status == 7
        assert output.read_bytes() == before
    finally:
        writer_lib.peare_writer_destroy(writer)
    assert output.read_bytes() == before

@pytest.mark.parametrize("codec", CODECS)
def test_rpm_creation_path_index_resets_after_abort_and_finish(writer_lib, tmp_path, codec):
    source = tmp_path / "payload.txt"
    source.write_bytes(b"RPM reused writer payload\n")
    output = tmp_path / "reused.rpm"
    before = b"untouched destination bytes\n"
    output.write_bytes(before)
    writer = _HANDLE()
    assert writer_lib.peare_writer_create(C.byref(writer)) == 0
    try:
        for outcome in ["abort", "conflict", "finish", "finish"]:
            assert writer_lib.peare_writer_create_begin_variant(writer, b"rpm", codec, str(output).encode()) == 0
            assert writer_lib.peare_writer_create_directory(writer, b"dir") == 0
            assert writer_lib.peare_writer_create_file(writer, str(source).encode(), b"dir/payload.txt") == 0
            assert writer_lib.peare_writer_create_file(writer, str(source).encode(), b"dir-other") == 0
            if outcome == "abort":
                writer_lib.peare_writer_abort(writer)
                assert output.read_bytes() == before
            elif outcome == "conflict":
                assert writer_lib.peare_writer_create_directory(writer, b"dir") == 7
                assert output.read_bytes() == before
            else:
                assert writer_lib.peare_writer_finish(writer) == 0
                assert_rpm_metadata(output, codec,
                                    {"dir": b"", "dir/payload.txt": source.read_bytes(), "dir-other": source.read_bytes()},
                                    {"dir"})
    finally:
        writer_lib.peare_writer_destroy(writer)
