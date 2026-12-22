"""Check independent QEMU QED images through the public Opener ABI."""

import hashlib
import os
from pathlib import Path
import shutil
import subprocess

import pytest

from test_source_files_abi import source_files

ROOT = Path(__file__).resolve().parent / "formats"
QED = ROOT / "qed"
MINIX = ROOT / "minix" / "fixtures"


@pytest.mark.parametrize("name", ("standard.qed", "small.qed"))
def test_qed_logical_disk(peare_lib, tmp_path, name):
    image = tmp_path / "disk.dat"
    shutil.copyfile(QED / "fixtures" / name, image)
    before = hashlib.sha256(image.read_bytes()).digest()
    opener = peare_lib.open_file(str(image))
    assert opener is not None
    with opener:
        assert opener.container_format() == "QED"
        assert opener.read_member_bytes("Whole disk") == (MINIX / "v1-14.img").read_bytes()
        assert source_files(opener) == {image.resolve()}
    assert hashlib.sha256(image.read_bytes()).digest() == before


@pytest.mark.parametrize("name,backing,expected", (
    ("layered.qed", "v1-14.img", "v2-30.img"),
    ("chain.qed", "small.qed", "v1-14.img"),
))
def test_qed_backing_chain(peare_lib, tmp_path, name, backing, expected):
    shutil.copyfile(QED / "cases" / name, tmp_path / name)
    source = QED / "fixtures" / backing if backing.endswith(".qed") else MINIX / backing
    shutil.copyfile(source, tmp_path / backing)
    opener = peare_lib.open_file(str(tmp_path / name))
    assert opener is not None
    with opener:
        assert opener.container_format() == "QED"
        assert opener.read_member_bytes("Whole disk") == (MINIX / expected).read_bytes()
        assert source_files(opener) == {(tmp_path / name).resolve(), (tmp_path / backing).resolve()}


def test_qed_missing_backing_fails(peare_lib, tmp_path):
    image = tmp_path / "layered.qed"
    shutil.copyfile(QED / "cases" / image.name, image)
    assert peare_lib.open_file(str(image)) is None


def test_qed_circular_backing_fails(peare_lib, tmp_path):
    image = tmp_path / "chain.qed"
    shutil.copyfile(QED / "cases" / image.name, image)
    shutil.copyfile(image, tmp_path / "small.qed")
    assert peare_lib.open_file(str(image)) is None


def test_qed_positioned_reads(peare_lib):
    from test_callback_source_abi import _find_resource

    expected = (MINIX / "v1-14.img").read_bytes()
    opener = peare_lib.open_file(str(QED / "fixtures" / "small.qed"))
    assert opener is not None
    with opener:
        resource, size = _find_resource(opener, "Whole disk")
        try:
            assert size == len(expected)
            for offset in (0, 8190, 32765, 65530, size - 519):
                length = min(519, size - offset)
                assert peare_lib.read_resource(resource, offset, length) == expected[offset:offset + length]
        finally:
            opener._L.peare_resource_destroy(resource)


def test_qed_zero_clusters_override_backing(peare_lib, tmp_path):
    image = tmp_path / "zero-override.qed"
    shutil.copyfile(QED / "cases" / image.name, image)
    shutil.copyfile(MINIX / "v1-14.img", tmp_path / "v1-14.img")
    opener = peare_lib.open_file(str(image))
    assert opener is not None
    with opener:
        assert opener.read_member_bytes("Whole disk") == bytes((MINIX / "v1-14.img").stat().st_size)


def test_qed_short_backing_and_explicit_raw(peare_lib, tmp_path):
    shutil.copyfile(MINIX / "v1-14.img", tmp_path / "v1-14.img")
    shutil.copyfile(QED / "fixtures" / "small.qed", tmp_path / "small.qed")
    for name, expected in (
        ("raw-backed.qed", (MINIX / "v1-14.img").read_bytes() + bytes(524288)),
        ("raw-named.qed", (QED / "fixtures" / "small.qed").read_bytes()),
    ):
        image = tmp_path / name
        shutil.copyfile(QED / "cases" / name, image)
        opener = peare_lib.open_file(str(image))
        assert opener is not None
        with opener:
            assert opener.read_member_bytes("Whole disk") == expected


def test_qed_partitioned_disk(peare_lib):
    opener = peare_lib.open_file(str(QED / "cases" / "partitioned.qed"))
    assert opener is not None
    with opener:
        assert opener.container_format() == "QED"
        rows = opener.normalized_tree()
        assert any(row["format"] == "UFS" and row["path"].endswith("passwords.txt") for row in rows)


@pytest.mark.parametrize("fmt", ("qcow2", "vdi", "vpc", "vhdx", "vmdk"))
def test_qed_external_disk_backing(peare_lib, tmp_path, fmt):
    qemu = os.environ.get("PEARE_QEMU_IMG")
    if not qemu or not Path(qemu).is_file():
        pytest.skip("Set PEARE_QEMU_IMG to qemu-img for independent backing tests")
    base = tmp_path / "base.img"
    image = tmp_path / "overlay.qed"
    raw = tmp_path / "expected.raw"
    source = MINIX / "v2-14.img"
    for args in (
        ("convert", "-f", "raw", "-O", fmt, str(source), str(base)),
        ("create", "-f", "qed", "-b", base.name, "-F", fmt, image.name),
        ("convert", "-f", "qed", "-O", "raw", image.name, raw.name),
    ):
        subprocess.run([qemu, *args], cwd=tmp_path, check=True, capture_output=True, timeout=120)
    opener = peare_lib.open_file(str(image))
    assert opener is not None
    with opener:
        assert opener.read_member_bytes("Whole disk") == raw.read_bytes()
        assert base.resolve() in source_files(opener)


def test_qed_empty_and_nested(peare_lib):
    opener = peare_lib.open_file(str(QED / "cases" / "small-empty.qed"))
    assert opener is not None
    with opener:
        assert opener.read_member_bytes("Whole disk") == bytes(8 * 1024 * 1024)
    opener = peare_lib.open_file(str(QED / "cases" / "nested.zip"))
    assert opener is not None
    with opener:
        rows = {r["path"]: r for r in opener.normalized_tree(recurse_empty_containers_only=True)}
        assert rows["standard.qed"]["format"] == "QED"
