"""Verify 2IMG sections and nested files against CiderPress II outputs."""

import ctypes as C
import hashlib
import shutil
import struct
from pathlib import Path

import pytest

from peare_opener import _Context, _HANDLE

ROOT = Path(__file__).parent / "formats" / "twoimg" / "fixtures"
PAYLOAD = Path(__file__).parent / "formats" / "dc42" / "payloads" / "HELLO.TXT"
DOS_HASH = "58f5bef7fe8ebfff821a21422f1c23a306134e89d8b5965933e236ffe8157228"
CASES = (
    ("dos.2mg", 0, "APPLE_DOS", DOS_HASH),
    ("prodos.2img", 1, "PRODOS", "daa6131adee04ee0501094546f8e68676f38554cc1ff1c9385fd290f3fb95c7a"),
    ("nibble13.2mg", 2, "APPLE_DOS", DOS_HASH),
    ("nibble16.2mg", 2, "APPLE_DOS", DOS_HASH),
)
SECTOR_HASHES = {
    "nibble13.2mg": "b4f5cbef8b0eba602364b23a0b44275035c9520ec767b7e0c9d5dc391e3f8f99",
    "nibble16.2mg": "61f911b03fd765f2cff90808e09537f430c26bec5164ec67befd09e02f2766f4",
}


def resources(opener):
    result = {}
    for folder in range(opener.folder_count()):
        for index in range(opener.resource_count(folder)):
            handle = _HANDLE()
            ctx = _Context()
            assert opener._L.peare_opener_open_resource_at(opener._h, folder, index, C.byref(handle)) == 0
            try:
                assert opener._L.peare_resource_get_context(handle, C.byref(ctx)) == 0
                try:
                    name = ctx.identifier_utf8.to_bytes().decode("utf-8")
                    assert name not in result
                    result[name] = handle
                finally:
                    opener._L.peare_resource_context_free(C.byref(ctx))
            except BaseException:
                opener._L.peare_resource_destroy(handle)
                raise
    return result


@pytest.mark.parametrize("filename,kind,filesystem,digest", CASES)
def test_twoimg_sections_and_nested_files(peare_lib, tmp_path, filename, kind, filesystem, digest):
    original = (ROOT / filename).read_bytes()
    renamed = tmp_path / "image-without-extension"
    shutil.copyfile(ROOT / filename, renamed)
    header = struct.unpack_from("<12I", original, 0)
    assert header[3] == kind
    data_offset, data_length, comment_offset, comment_length, creator_offset, creator_length = header[6:12]
    opener = peare_lib.open_file(str(renamed))
    assert opener is not None
    with opener:
        assert opener.container_format() == "TWOIMG"
        found = resources(opener)
        try:
            if kind == 2:
                nibble = peare_lib.read_resource(found["Nibble data"], 0, data_length)
                assert nibble == original[data_offset:data_offset + data_length]
                size = 116480 if filename == "nibble13.2mg" else 143360
                disk = peare_lib.read_resource(found["Disk data"], 0, size)
                assert hashlib.sha256(disk).hexdigest() == SECTOR_HASHES[filename]
            else:
                disk = peare_lib.read_resource(found["Disk data"], 0, data_length)
                assert disk == original[data_offset:data_offset + data_length]
            for name, offset, length in (("Comment", comment_offset, comment_length),
                                         ("Creator data", creator_offset, creator_length)):
                assert (name in found) == bool(length)
                if length:
                    assert peare_lib.read_resource(found[name], 0, length) == original[offset:offset + length]
            source = _HANDLE()
            try:
                assert opener._L.peare_resource_get_source(found["Disk data"], C.byref(source)) == 0
                child = peare_lib._open_source(source)
                assert child is not None
                with child:
                    assert child.container_format() == filesystem
                    payload = child.read_member_bytes("HELLO.TXT")
                    assert hashlib.sha256(payload).hexdigest() == digest
                    if filesystem == "PRODOS":
                        assert payload == PAYLOAD.read_bytes()
            finally:
                if source:
                    opener._L.peare_source_destroy(source)
        finally:
            for handle in found.values():
                opener._L.peare_resource_destroy(handle)
    assert renamed.read_bytes() == original
