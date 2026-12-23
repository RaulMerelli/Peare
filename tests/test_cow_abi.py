"""Read independent QEMU and UML COW images through the public ABI."""

import hashlib
from pathlib import Path
import shutil

import pytest

from test_source_files_abi import source_files

FORMATS = Path(__file__).resolve().parent / "formats"
COW = FORMATS / "cow"
BASE = FORMATS / "minix" / "fixtures" / "v1-14.img"
OVERLAY_SHA256 = "96e632f7ff36f2801aa0d30bc17aa123938c3c5fa9fdedc95e2155a658b4a2fb"


def test_cow_standalone(peare_lib):
    opener = peare_lib.open_file(str(COW / "fixtures" / "standard.cow"))
    assert opener is not None
    with opener:
        assert opener.container_format() == "COW"
        assert opener.read_member_bytes("Whole disk") == BASE.read_bytes()


@pytest.mark.parametrize("name", ("empty.cow", "overlay.cow", "uml-v3.cow", "uml-v3-padded.cow"))
def test_cow_backing(peare_lib, tmp_path, name):
    image = tmp_path / name
    base = tmp_path / "base.img"
    shutil.copyfile(COW / "cases" / name, image)
    shutil.copyfile(BASE, base)
    before = hashlib.sha256(image.read_bytes()).digest()
    expected = bytearray(BASE.read_bytes())
    if name == "overlay.cow":
        expected[512:1024] = b"\x5a" * 512
        assert hashlib.sha256(expected).hexdigest() == OVERLAY_SHA256
    opener = peare_lib.open_file(str(image))
    assert opener is not None
    with opener:
        assert opener.container_format() == "COW"
        assert opener.read_member_bytes("Whole disk") == expected
        assert source_files(opener) == {image.resolve(), base.resolve()}
    assert hashlib.sha256(image.read_bytes()).digest() == before


def test_cow_chain(peare_lib, tmp_path):
    for name in ("chain.cow", "overlay.cow"):
        shutil.copyfile(COW / "cases" / name, tmp_path / name)
    shutil.copyfile(BASE, tmp_path / "base.img")
    expected = bytearray(BASE.read_bytes())
    expected[512:1024] = b"\x5a" * 512
    opener = peare_lib.open_file(str(tmp_path / "chain.cow"))
    assert opener is not None
    with opener:
        assert opener.read_member_bytes("Whole disk") == expected
        assert source_files(opener) == {p.resolve() for p in tmp_path.iterdir()}


def test_cow_without_backing_reads_zeroes(peare_lib):
    opener = peare_lib.open_file(str(COW / "cases" / "no-base.cow"))
    assert opener is not None
    with opener:
        assert opener.read_member_bytes("Whole disk") == bytes(4 * 1024 * 1024)


def test_cow_missing_and_circular_backing(peare_lib, tmp_path):
    image = tmp_path / "overlay.cow"
    shutil.copyfile(COW / "cases" / image.name, image)
    assert peare_lib.open_file(str(image)) is None
    shutil.copyfile(image, tmp_path / "base.img")
    assert peare_lib.open_file(str(image)) is None


def test_cow_truncated_bitmap(peare_lib, tmp_path):
    image = tmp_path / "truncated.cow"
    shutil.copyfile(COW / "fixtures" / "standard.cow", image)
    with image.open("r+b") as f:
        f.truncate(1100)
    assert peare_lib.open_file(str(image)) is None


def test_cow_positioned_and_nested(peare_lib):
    from test_callback_source_abi import _find_resource

    expected = BASE.read_bytes()
    opener = peare_lib.open_file(str(COW / "fixtures" / "standard.cow"))
    assert opener is not None
    with opener:
        resource, size = _find_resource(opener, "Whole disk")
        try:
            assert size == len(expected)
            for offset in (0, 511, 4095, 32765, size - 519):
                assert peare_lib.read_resource(resource, offset, 519) == expected[offset:offset + 519]
        finally:
            opener._L.peare_resource_destroy(resource)
    opener = peare_lib.open_file(str(COW / "cases" / "nested.zip"))
    assert opener is not None
    with opener:
        rows = {r["path"]: r for r in opener.normalized_tree(recurse_empty_containers_only=True)}
        assert rows["standard.cow"]["format"] == "COW"
