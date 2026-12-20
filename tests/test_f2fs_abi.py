"""Read an independently generated F2FS image through the public Opener ABI."""

import ctypes as C
import gzip
import hashlib
import shutil
import struct
from pathlib import Path

import pytest
import zstandard

from peare_opener import _Context, _HANDLE

SAMPLE = Path(__file__).parent / "formats" / "f2fs" / "samples" / "f2fs.img.zst"
LZ4_SAMPLE = SAMPLE.with_name("f2fs-lz4.img.gz")


@pytest.fixture(scope="module")
def image(tmp_path_factory):
    path = tmp_path_factory.mktemp("f2fs") / "volume.dat"
    with SAMPLE.open("rb") as src, path.open("wb") as dst:
        zstandard.ZstdDecompressor().copy_stream(src, dst)
    return path


@pytest.fixture(scope="module")
def lz4_image(tmp_path_factory):
    path = tmp_path_factory.mktemp("f2fs-lz4") / "volume.dat"
    with gzip.open(LZ4_SAMPLE, "rb") as src, path.open("wb") as dst:
        shutil.copyfileobj(src, dst)
    # The upstream fixture trims the unused zero tail of the kernel image.
    with path.open("r+b") as volume:
        volume.seek(1024 + 36)
        blocks = struct.unpack("<Q", volume.read(8))[0]
        assert volume.seek(0, 2) <= blocks * 4096
        volume.truncate(blocks * 4096)
    return path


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


def child(lib, opener, name):
    handle, _ = resource(opener, name)
    source = _HANDLE()
    try:
        assert opener._L.peare_resource_get_source(handle, C.byref(source)) == 0
        result = lib._open_source(source)
        assert result is not None
        return result
    finally:
        if source:
            opener._L.peare_source_destroy(source)
        opener._L.peare_resource_destroy(handle)


def test_f2fs_tree_and_payloads(peare_lib, image):
    opener = peare_lib.open_file(str(image))
    assert opener is not None
    with opener:
        assert opener.container_format() == "F2FS"
        with child(peare_lib, opener, "a") as a:
            with child(peare_lib, a, "b") as b:
                with child(peare_lib, b, "c") as c:
                    assert c.read_member_bytes("inlined") == b"inline_data\n"
                    expected = bytes(4096 * 8) + b"01234567"
                    assert c.read_member_bytes("regular") == expected
                    assert c.read_member_bytes("hardlink") == expected
                    assert c.read_member_bytes("symlink") == b"regular"
                    assert c.read_member_bytes("chowned") == b""


def test_f2fs_large_directory(peare_lib, image):
    opener = peare_lib.open_file(str(image))
    assert opener is not None
    with opener:
        with child(peare_lib, opener, "large_dir") as directory:
            assert sum(directory.resource_count(i) for i in range(directory.folder_count())) == 2001
            assert directory.read_member_bytes("2000") == b""
        with child(peare_lib, opener, "large_dir2") as directory:
            assert sum(directory.resource_count(i) for i in range(directory.folder_count())) == 1
            assert directory.read_member_bytes("2000") == b""


def test_f2fs_sparse_indirect_reads(peare_lib, image):
    opener = peare_lib.open_file(str(image))
    assert opener is not None
    with opener:
        handle, size = resource(opener, "sparse.dat")
        try:
            assert size == 104671684 * 4096 + 3
            assert peare_lib.read_resource(handle, 0, 3) == b"foo"
            for block in (1, 923, 1941, 2959, 1039283, 104671683):
                assert peare_lib.read_resource(handle, block * 4096, 32) == bytes(32)
            assert peare_lib.read_resource(handle, size - 3, 3) == b"bar"
        finally:
            opener._L.peare_resource_destroy(handle)


def test_f2fs_verity_payloads(peare_lib, image):
    opener = peare_lib.open_file(str(image))
    assert opener is not None
    with opener:
        with child(peare_lib, opener, "verity") as directory:
            assert directory.read_member_bytes("inlined") == b"inline_data\n"
            assert directory.read_member_bytes("regular") == bytes(4096 * 8) + b"01234567"
            assert directory.read_member_bytes("merkle_layers.dat") == b"foo" + bytes(4096 * 130 - 3) + b"bar"


def test_f2fs_encrypted_names_are_not_plaintext(peare_lib, image):
    opener = peare_lib.open_file(str(image))
    assert opener is not None
    with opener:
        with child(peare_lib, opener, "fscrypt") as directory:
            names = []
            types = []
            for folder in range(directory.folder_count()):
                for index in range(directory.resource_count(folder)):
                    handle = _HANDLE()
                    assert directory._L.peare_opener_open_resource_at(directory._h, folder, index, C.byref(handle)) == 0
                    ctx = _Context()
                    try:
                        assert directory._L.peare_resource_get_context(handle, C.byref(ctx)) == 0
                        names.append(ctx.identifier_utf8.to_bytes().decode("utf-8"))
                        types.append(ctx.type_utf8.to_bytes().decode("utf-8"))
                    finally:
                        directory._L.peare_resource_context_free(C.byref(ctx))
                        directory._L.peare_resource_destroy(handle)
            assert names and all(name.startswith("%") for name in names)
            assert "F2FS_ENCRYPTED" in types


def test_f2fs_kernel_lz4_payloads(peare_lib, lz4_image):
    opener = peare_lib.open_file(str(lz4_image))
    assert opener is not None
    expected = {
        "compressible.bin": "503e89246b2e576eebb1b5e1e1fd88c01da992ee6eb33d5af4a807fedb51703b",
        "mixed.bin": "ffec5626adf602978c051e4c030012ed2066225e1fc8f5147992cf64ecbd86aa",
    }
    with opener:
        assert opener.container_format() == "F2FS"
        for name, digest in expected.items():
            handle, size = resource(opener, name)
            try:
                result = hashlib.sha256()
                for offset in range(0, size, 65536):
                    length = min(65536, size - offset)
                    data = peare_lib.read_resource(handle, offset, length)
                    assert len(data) == length
                    result.update(data)
                assert result.hexdigest() == digest
            finally:
                opener._L.peare_resource_destroy(handle)
