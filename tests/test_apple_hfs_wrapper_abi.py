"""Read an independently formatted HFS-wrapped HFS+ volume through the ABI."""

import ctypes as C
import gzip
import hashlib
import shutil
from pathlib import Path

import pytest

from test_callback_source_abi import CallbackSource, _find_resource
from peare_opener import _HANDLE

ROOT = Path(__file__).parent / "formats"
SAMPLE = ROOT / "apple_hfs_wrapper" / "fixtures" / "wrapped.img.gz"
PAYLOAD = ROOT / "dc42" / "payloads" / "HELLO.TXT"


@pytest.fixture(scope="module")
def image(tmp_path_factory):
    path = tmp_path_factory.mktemp("hfs-wrapper") / "volume"
    with gzip.open(SAMPLE, "rb") as src, path.open("wb") as dst:
        shutil.copyfileobj(src, dst)
    return path


def assert_volume(opener):
    assert opener.container_format() == "HFSPLUS"
    rows = {r["path"]: r for r in opener.normalized_tree()}
    assert set(rows) == {"Documents", "Documents/HELLO.TXT"}
    assert rows["Documents/HELLO.TXT"]["sha256"] == hashlib.sha256(PAYLOAD.read_bytes()).hexdigest()


def test_wrapped_hfsplus_file(peare_lib, image):
    opener = peare_lib.open_file(str(image))
    assert opener is not None
    with opener:
        assert_volume(opener)
        entry, _ = _find_resource(opener, "Documents")
        source = _HANDLE()
        try:
            assert opener._L.peare_resource_get_source(entry, C.byref(source)) == 0
            child = peare_lib._open_source(source)
            assert child is not None
            with child:
                assert child.read_member_bytes("HELLO.TXT") == PAYLOAD.read_bytes()
        finally:
            if source:
                opener._L.peare_source_destroy(source)
            opener._L.peare_resource_destroy(entry)


def test_wrapped_hfsplus_nested(peare_lib):
    opener = peare_lib.open_file(str(SAMPLE))
    assert opener is not None
    with opener:
        rows = {r["path"]: r for r in opener.normalized_tree()}
        assert rows["wrapped.img"]["format"] == "HFSPLUS"
        assert rows["wrapped.img/Documents/HELLO.TXT"]["sha256"] == hashlib.sha256(PAYLOAD.read_bytes()).hexdigest()


def test_wrapped_hfsplus_callback(peare_lib, image):
    source = CallbackSource(peare_lib, image, mode="bulk", name="volume")
    try:
        opener = peare_lib._open_source(source.handle)
        assert opener is not None
        with opener:
            assert_volume(opener)
    finally:
        if source.handle:
            peare_lib._lib.peare_source_destroy(source.handle)
