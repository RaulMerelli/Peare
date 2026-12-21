"""Read independently created Macintosh MFS volumes through the public ABI."""

import ctypes as C
import hashlib
import shutil
from pathlib import Path

import pytest

ROOT = Path(__file__).parent / "formats"
FIXTURES = ROOT / "apple_mfs" / "fixtures"
HELLO = ROOT / "dc42" / "payloads" / "HELLO.TXT"
DATA = ROOT / "apple_single" / "fixtures" / "sample-data.txt"
RESOURCE = ROOT / "apple_single" / "fixtures" / "sample-resource.txt"
LARGE = ROOT / "jffs2" / "fixtures" / "plain.bin"
FILLER = ROOT / "erofs" / "containers" / "nested.zip"


@pytest.mark.parametrize("filename", ("classic.dsk", "multi.dsk", "fragmented.dsk", "names.dsk"))
def test_mfs_volume(peare_lib, tmp_path, filename):
    image = tmp_path / "volume"
    shutil.copyfile(FIXTURES / filename, image)
    opener = peare_lib.open_file(str(image))
    assert opener is not None
    with opener:
        assert opener.container_format() == "MFS"
        if filename == "classic.dsk":
            expected = {"Hello": HELLO, "Dual Fork/Data Fork": DATA,
                        "Dual Fork/Resource Fork": RESOURCE}
        elif filename == "multi.dsk":
            expected = {"Large": LARGE, "Dual Fork/Data Fork": DATA,
                        "Dual Fork/Resource Fork": RESOURCE}
        elif filename == "fragmented.dsk":
            expected = {"A" * 205: FILLER, "C" * 205: FILLER, "Large": LARGE}
        else:
            expected = {name: HELLO for name in ("Caf\u00e9", "A%2FB", "A%25B", "%2E", "%2E%2E")}
        rows = {r["path"]: r for r in opener.normalized_tree(recurse_containers={"MFS"})}
        assert set(rows) == set(expected) | ({"Empty"} if filename == "classic.dsk" else set()) | (
            {"Dual Fork"} if filename in ("classic.dsk", "multi.dsk") else set())
        for name, source in expected.items():
            data = source.read_bytes()
            assert rows[name]["size"] == len(data)
            assert rows[name]["sha256"] == hashlib.sha256(data).hexdigest()
        if filename == "classic.dsk":
            assert rows["Empty"]["size"] == 0
            assert opener.read_member_bytes("Empty") == b""


def test_mfs_fragmented_positioned_reads(peare_lib):
    from test_callback_source_abi import _find_resource

    opener = peare_lib.open_file(str(FIXTURES / "fragmented.dsk"))
    assert opener is not None
    with opener:
        entry, size = _find_resource(opener, "Large")
        try:
            data = LARGE.read_bytes()
            assert size == len(data)
            for offset in range(0, size, 1009):
                length = min(2049, size - offset)
                assert peare_lib.read_resource(entry, offset, length) == data[offset:offset + length]
        finally:
            opener._L.peare_resource_destroy(entry)


def test_mfs_resource_only_file(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "forks.dsk"))
    assert opener is not None
    with opener:
        rows = {r["path"]: r for r in opener.normalized_tree(recurse_containers={"MFS"})}
        assert rows["Data Only"]["sha256"] == hashlib.sha256(DATA.read_bytes()).hexdigest()
        assert rows["Resource Only/Data Fork"]["size"] == 0
        assert rows["Resource Only/Resource Fork"]["sha256"] == hashlib.sha256(
            RESOURCE.read_bytes()).hexdigest()


def test_mfs_nested_zip(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES.parent / "containers" / "nested.zip"))
    assert opener is not None
    with opener:
        rows = {r["path"]: r for r in opener.normalized_tree()}
        assert rows["classic.dsk"]["format"] == "MFS"
        assert rows["classic.dsk/Dual Fork/Resource Fork"]["sha256"] == hashlib.sha256(
            RESOURCE.read_bytes()).hexdigest()


def test_mfs_cyclic_allocation_chain_fails_on_read(peare_lib, tmp_path):
    image = bytearray((FIXTURES / "multi.dsk").read_bytes())
    directory = int.from_bytes(image[1038:1040], "big") * 512
    block = int.from_bytes(image[directory + 22:directory + 24], "big")
    index = block - 2
    offset = 1088 + index * 3 // 2
    if index % 2:
        image[offset] = (image[offset] & 0xF0) | (block >> 8)
        image[offset + 1] = block & 0xFF
    else:
        image[offset] = block >> 4
        image[offset + 1] = (image[offset + 1] & 0x0F) | ((block & 0x0F) << 4)
    path = tmp_path / "cyclic"
    path.write_bytes(image)
    opener = peare_lib.open_file(str(path))
    assert opener is not None
    with opener:
        from peare_opener import _HANDLE

        find = opener._L.peare_opener_find_resource
        find.argtypes = [_HANDLE, C.c_char_p, C.c_char_p, C.c_char_p, C.POINTER(_HANDLE)]
        find.restype = C.c_int
        entry = _HANDLE()
        status = find(opener._h, b"MFS_FILE", b"Large", None, C.byref(entry))
        if entry:
            opener._L.peare_resource_destroy(entry)
        assert status != 0
