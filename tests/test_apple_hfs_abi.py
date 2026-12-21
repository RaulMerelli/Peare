"""Read independently created classic Macintosh HFS volumes through the ABI."""

import ctypes as C
import hashlib
import shutil
from pathlib import Path

import pytest

from peare_opener import _HANDLE

ROOT = Path(__file__).parent / "formats"
FIXTURES = ROOT / "apple_hfs" / "fixtures"
HELLO = ROOT / "dc42" / "payloads" / "HELLO.TXT"
DATA = ROOT / "apple_single" / "fixtures" / "sample-data.txt"
RESOURCE = ROOT / "apple_single" / "fixtures" / "sample-resource.txt"
LARGE = ROOT / "jffs2" / "fixtures" / "plain.bin"
FILLER = ROOT / "erofs" / "containers" / "nested.zip"


def assert_file(opener, path, source):
    data = source.read_bytes()
    assert opener.read_member_bytes(path) == data
    rows = {r["path"]: r for r in opener.normalized_tree(recurse_containers=False)}
    assert rows[path]["size"] == len(data)
    assert rows[path]["sha256"] == hashlib.sha256(data).hexdigest()


@pytest.mark.parametrize("filename", ("classic.po", "catalog.po", "overflow.po"))
def test_classic_hfs_without_extension(peare_lib, tmp_path, filename):
    image = tmp_path / "volume"
    shutil.copyfile(FIXTURES / filename, image)
    opener = peare_lib.open_file(str(image))
    assert opener is not None
    with opener:
        assert opener.container_format() == "HFS"
        if filename == "classic.po":
            rows = {r["path"]: r for r in opener.normalized_tree()}
            assert rows["Caf\u00e9.txt"]["sha256"] == hashlib.sha256(HELLO.read_bytes()).hexdigest()
            assert rows["Documents/Nested/peare-sample.txt/Data Fork"]["sha256"] == hashlib.sha256(DATA.read_bytes()).hexdigest()
            assert rows["Documents/Nested/peare-sample.txt/Resource Fork"]["sha256"] == hashlib.sha256(RESOURCE.read_bytes()).hexdigest()
        elif filename == "catalog.po":
            rows = {r["path"] for r in opener.normalized_tree(recurse_containers=False)}
            assert rows == {f"P{i:03}.TXT" for i in range(220)}
            for name in sorted(rows):
                assert opener.read_member_bytes(name) == HELLO.read_bytes()
        else:
            assert_file(opener, "plain.bin", LARGE)
            rows = {r["path"] for r in opener.normalized_tree(recurse_containers=False)}
            assert rows == {"plain.bin"} | {f"S{i:02}.BIN" for i in range(2, 35, 2)}
            for i in range(2, 35, 2):
                assert opener.read_member_bytes(f"S{i:02}.BIN") == FILLER.read_bytes()


def test_hfs_positioned_fragmented_reads(peare_lib):
    from test_callback_source_abi import _find_resource

    opener = peare_lib.open_file(str(FIXTURES / "overflow.po"))
    assert opener is not None
    with opener:
        entry, size = _find_resource(opener, "plain.bin")
        try:
            expected = LARGE.read_bytes()
            assert size == len(expected)
            for offset in range(0, size, 1009):
                count = min(2049, size - offset)
                assert peare_lib.read_resource(entry, offset, count) == expected[offset:offset + count]
        finally:
            opener._L.peare_resource_destroy(entry)


def test_hfs_nested_zip(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES.parent / "containers" / "nested.zip"))
    assert opener is not None
    with opener:
        rows = {r["path"]: r for r in opener.normalized_tree()}
        assert rows["classic.po"]["format"] == "HFS"
        path = "classic.po/Documents/Nested/peare-sample.txt/Resource Fork"
        assert rows[path]["sha256"] == hashlib.sha256(RESOURCE.read_bytes()).hexdigest()


def test_hfs_disk_copy_wrapper(peare_lib):
    from test_dc42_abi import resource

    opener = peare_lib.open_file(str(FIXTURES / "classic.image"))
    assert opener is not None
    with opener:
        assert opener.container_format() == "DC42"
        handle, _ = resource(opener, "Disk data")
        source = _HANDLE()
        try:
            assert opener._L.peare_resource_get_source(handle, C.byref(source)) == 0
            child = peare_lib._open_source(source)
            assert child is not None
            with child:
                assert child.container_format() == "HFS"
                assert_file(child, "Caf\u00e9.txt", HELLO)
        finally:
            if source:
                opener._L.peare_source_destroy(source)
            opener._L.peare_resource_destroy(handle)
