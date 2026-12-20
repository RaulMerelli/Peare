"""Read independent Disk Copy 4.2 images through the public Opener ABI."""

import ctypes as C
import hashlib
import shutil
from pathlib import Path

import pytest

from peare_opener import _Context, _HANDLE

ROOT = Path(__file__).parent / "formats" / "dc42"
CASES = (
    ("gcr400.image", 400, True, "42a594f4b61bc2ba5d8e346a38f54cb1a2277c75fe63bfb63f71c8b418fb31ab"),
    ("gcr800.image", 800, True, "decc128fea1b35c2244c93019a5037dd82fd1100d376fbfd355efde8f6d6c367"),
    ("mfm720.image", 720, False, "4441413fd134623761a828b41f4729686c6c9f87d304b375eec78dd8001e527b"),
    ("mfm1440.image", 1440, False, "4b808cc36a2577876bba8434ce8ee22fd8bb4ab0da6bc0c1dac7ff4832a97965"),
)


def resource(opener, name):
    for folder in range(opener.folder_count()):
        for index in range(opener.resource_count(folder)):
            handle = _HANDLE()
            assert opener._L.peare_opener_open_resource_at(opener._h, folder, index, C.byref(handle)) == 0
            ctx = _Context()
            assert opener._L.peare_resource_get_context(handle, C.byref(ctx)) == 0
            try:
                match = ctx.identifier_utf8.to_bytes().decode("utf-8") == name
                size = int(ctx.data_size)
            finally:
                opener._L.peare_resource_context_free(C.byref(ctx))
            if match:
                return handle, size
            opener._L.peare_resource_destroy(handle)
    raise AssertionError(f"Missing resource {name}")


@pytest.mark.parametrize("filename,kib,tags,digest", CASES)
def test_disk_copy_resources(peare_lib, tmp_path, filename, kib, tags, digest):
    source = ROOT / "fixtures" / filename
    raw = source.read_bytes()
    assert hashlib.sha256(raw).hexdigest() == digest
    renamed = tmp_path / "image-without-extension"
    shutil.copyfile(source, renamed)
    opener = peare_lib.open_file(str(renamed))
    assert opener is not None
    with opener:
        assert opener.container_format() == "DC42"
        handle, size = resource(opener, "Disk data")
        try:
            assert size == kib * 1024
            for offset in range(0, size, 65536):
                count = min(65536, size - offset)
                assert peare_lib.read_resource(handle, offset, count) == raw[84 + offset:84 + offset + count]
        finally:
            opener._L.peare_resource_destroy(handle)
        if tags:
            handle, size = resource(opener, "Sector tags")
            try:
                assert size == kib * 12
                assert peare_lib.read_resource(handle, 0, size) == raw[84 + kib * 1024:]
            finally:
                opener._L.peare_resource_destroy(handle)
        else:
            assert sum(opener.resource_count(i) for i in range(opener.folder_count())) == 1


@pytest.mark.parametrize("filename", ("gcr800.image", "mfm720.image", "mfm1440.image"))
def test_disk_copy_nested_prodos(peare_lib, filename):
    opener = peare_lib.open_file(str(ROOT / "fixtures" / filename))
    assert opener is not None
    with opener:
        handle, _ = resource(opener, "Disk data")
        source = _HANDLE()
        try:
            assert opener._L.peare_resource_get_source(handle, C.byref(source)) == 0
            child = peare_lib._open_source(source)
            assert child is not None
            with child:
                assert child.container_format() == "PRODOS"
                assert child.read_member_bytes("HELLO.TXT") == (ROOT / "payloads" / "HELLO.TXT").read_bytes()
        finally:
            if source:
                opener._L.peare_source_destroy(source)
            opener._L.peare_resource_destroy(handle)
