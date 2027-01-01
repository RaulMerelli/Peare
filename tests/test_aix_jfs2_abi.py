"""Exercise the synthetic AIX JFS2/LVM fixture through the public Opener ABI."""

import ctypes as C
import hashlib
import shutil
import zipfile
from pathlib import Path

import pytest
import zstandard

from peare_opener import _HANDLE
from test_callback_source_abi import CallbackSource, _find_resource, _open_parts


FIXTURE = Path(__file__).parent / "fixtures" / "aix-jfs2-lvm"
DISKS = (FIXTURE / "disk0.img.zst", FIXTURE / "disk1.img.zst")
def _pattern(seed, size):
    value = (seed * 2654435761) & 0xFFFFFFFF | 1
    result = bytearray()
    for _ in range(size):
        value ^= (value << 13) & 0xFFFFFFFF
        value ^= value >> 17
        value ^= (value << 5) & 0xFFFFFFFF
        result.append(value & 0xFF)
    return bytes(result)


HELLO_SHA256 = hashlib.sha256(_pattern(4, 5000)).hexdigest()


@pytest.fixture(scope="module")
def images(tmp_path_factory):
    root = tmp_path_factory.mktemp("aix-jfs2")
    paths = []
    for number, compressed in enumerate(DISKS):
        path = root / f"pv{number}.img"
        with compressed.open("rb") as src, path.open("wb") as dst:
            zstandard.ZstdDecompressor().copy_stream(src, dst)
        paths.append(path)
    return tuple(paths)


def _sources(lib, paths):
    return [CallbackSource(lib, path, mode="bulk", name=path.name) for path in paths]


def _assert_jfs2_tree(opener):
    assert opener.container_format() == "JFS2"
    for name in {"big", "dir", "hello", "link", "longlink", "prealloc"}:
        resource, _ = _find_resource(opener, name)
        opener._L.peare_resource_destroy(resource)
    payload = opener.read_member_bytes("hello")
    assert len(payload) == 5000
    assert hashlib.sha256(payload).hexdigest() == HELLO_SHA256
    assert opener.read_member_bytes("link") == b"dir/hello"
    expected_prealloc = _pattern(8, 4096) + bytes(4096)
    assert opener.read_member_bytes("prealloc") == expected_prealloc
    sparse = opener.read_member_bytes("big", max_size=5 * 1024 * 1024)
    data_blocks = _pattern(6, 600 * 4096)
    expected_sparse = b"".join(data_blocks[i * 4096:(i + 1) * 4096] + bytes(4096)
                              for i in range(600))
    assert sparse == expected_sparse


def _open_child(peare_lib, opener, name):
    resource, _ = _find_resource(opener, name)
    source = _HANDLE()
    try:
        assert opener._L.peare_resource_get_source(resource, C.byref(source)) == 0
    finally:
        opener._L.peare_resource_destroy(resource)
    try:
        child = peare_lib._open_source(source)
        assert child is not None
        return child
    finally:
        peare_lib._lib.peare_source_destroy(source)


def test_aix_jfs2_lvm_public_abi_and_reversed_pv_order(peare_lib, images):
    sources = _sources(peare_lib, images)
    try:
        for order in (sources, list(reversed(sources))):
            status, opener = _open_parts(peare_lib, order)
            assert status == 0 and opener is not None
            with opener:
                _assert_jfs2_tree(opener)
                with _open_child(peare_lib, opener, "dir") as directory:
                    assert directory.container_format() == "JFS2"
                    assert directory.resource_count(0) == 200
                    assert directory.read_member_bytes("entry_0000_") == _pattern(4, 5000)
    finally:
        for source in sources:
            peare_lib._lib.peare_source_destroy(source.handle)


def test_aix_jfs2_rejects_truncated_and_non_lvm_parts(peare_lib, tmp_path, images):
    truncated = tmp_path / "truncated-pv.img"
    shutil.copyfile(images[0], truncated)
    with truncated.open("r+b") as stream:
        stream.truncate(1024)
    paths = (truncated, images[1])
    sources = _sources(peare_lib, paths)
    try:
        status, opener = _open_parts(peare_lib, sources)
        if opener is not None:
            opener.close()
        assert status != 0
    finally:
        for source in sources:
            peare_lib._lib.peare_source_destroy(source.handle)


def test_aix_jfs2_rejects_bad_vgda_copies(peare_lib, tmp_path, images):
    paths = []
    for number, original in enumerate(images):
        path = tmp_path / f"bad-vgda-{number}.img"
        shutil.copyfile(original, path)
        with path.open("r+b") as stream:
            for sector in (136, 2242):
                stream.seek(sector * 512)
                stream.write(bytes(512))
        paths.append(path)
    sources = _sources(peare_lib, paths)
    try:
        status, opener = _open_parts(peare_lib, sources)
        if opener is not None:
            opener.close()
        assert status != 0
    finally:
        for source in sources:
            peare_lib._lib.peare_source_destroy(source.handle)


def test_aix_jfs2_nested_dispatch_from_zip(peare_lib, tmp_path, images):
    archive = tmp_path / "aix-pvs.zip"
    with zipfile.ZipFile(archive, "w", compression=zipfile.ZIP_STORED) as output:
        for index, path in enumerate(images):
            output.write(path, f"pv{index}.img")
    outer = peare_lib.open_file(str(archive))
    assert outer is not None
    nested_sources = []
    try:
        assert outer.container_format() == "ZIP"
        for name in ("pv0.img", "pv1.img"):
            resource, _ = _find_resource(outer, name)
            source = _HANDLE()
            try:
                assert outer._L.peare_resource_get_source(resource, C.byref(source)) == 0
            finally:
                outer._L.peare_resource_destroy(resource)
            nested_sources.append(source)
        handles = (_HANDLE * len(nested_sources))(*nested_sources)
        child_handle = _HANDLE()
        assert peare_lib._lib.peare_opener_create(C.byref(child_handle)) == 0
        child = None
        try:
            status = peare_lib._lib.peare_opener_open_parts(child_handle, handles, len(nested_sources))
            assert status == 0
            from peare_opener import Opener
            child = Opener(peare_lib, child_handle)
            _assert_jfs2_tree(child)
        finally:
            if child is not None:
                child.close()
            else:
                peare_lib._lib.peare_opener_destroy(child_handle)
    finally:
        for source in nested_sources:
            peare_lib._lib.peare_source_destroy(source)
        outer.close()
