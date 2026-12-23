"""Check Bochs disk images and journals through the public Opener ABI."""

import hashlib
from pathlib import Path
import shutil

import pytest

from test_source_files_abi import source_files

FORMATS = Path(__file__).resolve().parent / "formats"
BOCHS = FORMATS / "bochs"
MINIX = FORMATS / "minix" / "fixtures"
SECTORS = (0, 3, 70, 400, 1024)


def expected_overlay():
    base = bytearray((MINIX / "v1-14.img").read_bytes())
    source = (MINIX / "v2-30.img").read_bytes()
    for sector in SECTORS:
        start = sector * 512
        base[start:start + 512] = source[start:start + 512]
    return bytes(base)


@pytest.mark.parametrize("name", ("growing.img", "sparse.img"))
def test_bochs_logical_disk(peare_lib, tmp_path, name):
    image = tmp_path / "image.dat"
    shutil.copyfile(BOCHS / "fixtures" / name, image)
    before = hashlib.sha256(image.read_bytes()).digest()
    opener = peare_lib.open_file(str(image))
    assert opener is not None
    with opener:
        assert opener.container_format() == "BOCHS"
        assert opener.read_member_bytes("Whole disk") == (MINIX / "v1-14.img").read_bytes()
        assert source_files(opener) == {image.resolve()}
    assert hashlib.sha256(image.read_bytes()).digest() == before


@pytest.mark.parametrize("kind", ("undoable", "volatile"))
def test_bochs_redolog(peare_lib, tmp_path, kind):
    base = tmp_path / "base.img"
    journal = tmp_path / "base.img.redolog"
    shutil.copyfile(MINIX / "v1-14.img", base)
    shutil.copyfile(BOCHS / "cases" / (kind + ".redolog"), journal)
    opener = peare_lib.open_file(str(journal))
    assert opener is not None
    with opener:
        assert opener.container_format() == "BOCHS"
        assert opener.read_member_bytes("Whole disk") == expected_overlay()
        assert source_files(opener) == {base.resolve(), journal.resolve()}


def test_bochs_sparse_parent(peare_lib, tmp_path):
    base, child = tmp_path / "layer0", tmp_path / "layer1"
    shutil.copyfile(BOCHS / "fixtures" / "sparse.img", base)
    shutil.copyfile(BOCHS / "cases" / "layer1", child)
    opener = peare_lib.open_file(str(child))
    assert opener is not None
    with opener:
        assert opener.read_member_bytes("Whole disk") == expected_overlay()
        assert source_files(opener) == {base.resolve(), child.resolve()}


def test_bochs_missing_redolog_base(peare_lib, tmp_path):
    journal = tmp_path / "missing.img.redolog"
    shutil.copyfile(BOCHS / "cases" / "undoable.redolog", journal)
    assert peare_lib.open_file(str(journal)) is None


def test_bochs_positioned_reads(peare_lib):
    from test_callback_source_abi import _find_resource

    expected = (MINIX / "v1-14.img").read_bytes()
    opener = peare_lib.open_file(str(BOCHS / "fixtures" / "growing.img"))
    assert opener is not None
    with opener:
        resource, size = _find_resource(opener, "Whole disk")
        try:
            assert size == len(expected)
            for offset in (0, 510, 8190, 32765, 65530, size - 519):
                assert peare_lib.read_resource(resource, offset, 519) == expected[offset:offset + 519]
        finally:
            opener._L.peare_resource_destroy(resource)


def test_bochs_nested_detection(peare_lib):
    opener = peare_lib.open_file(str(BOCHS / "cases" / "nested.zip"))
    assert opener is not None
    with opener:
        rows = {r["path"]: r for r in opener.normalized_tree(recurse_empty_containers_only=True)}
        assert rows["growing.img"]["format"] == "BOCHS"
        assert rows["sparse.img"]["format"] == "BOCHS"
