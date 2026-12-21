"""Read independent Amiga RDB and OFS/FFS images through the public ABI."""

import hashlib
from pathlib import Path
import shutil

import pytest

ROOT = Path(__file__).parent / "formats"
FIXTURES = ROOT / "amiga_rdb" / "fixtures"
HELLO = ROOT / "dc42" / "payloads" / "HELLO.TXT"
LARGE = ROOT / "jffs2" / "fixtures" / "plain.bin"
DATA = ROOT / "apple_single" / "fixtures" / "sample-data.txt"


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


@pytest.mark.parametrize("filename, expected", [
    ("dual.hdf", {"Partition 1 \u2014 Amiga DH0/HELLO.TXT": HELLO,
                  "Partition 1 \u2014 Amiga DH0/Nested/Large.bin": LARGE,
                  "Partition 2 \u2014 Amiga DH1/sample-data.txt": DATA}),
    ("large-block.hdf", {"Partition 1 \u2014 Amiga DH0/HELLO.TXT": HELLO}),
    ("variants.hdf", {"Partition 1 \u2014 Amiga DH0/HELLO.TXT": HELLO,
                      "Partition 1 \u2014 Amiga DH0/Alias": HELLO,
                      "Partition 2 \u2014 Amiga DH1/sample-data.txt": DATA}),
])
def test_rdb_partitions(peare_lib, tmp_path, filename, expected):
    path = tmp_path / "disk-without-extension"
    shutil.copyfile(FIXTURES / filename, path)
    opener = peare_lib.open_file(str(path))
    assert opener is not None
    with opener:
        assert opener.container_format() == "RAW_DISK"
        rows = {r["path"]: r for r in opener.normalized_tree(recurse_containers={"AMIGA_VOLUME", "FLOPPY_IMAGE"})}
        for name, source in expected.items():
            assert rows[name]["size"] == source.stat().st_size
            assert rows[name]["sha256"] == digest(source)
        if filename == "variants.hdf":
            target = rows["Partition 1 \u2014 Amiga DH0/SoftLink"]
            assert target["sha256"] == hashlib.sha256(b"HELLO.TXT").hexdigest()
        if filename == "dual.hdf":
            assert "Partition 3 \u2014 Amiga DH2" in rows  # Unformatted, not a filesystem.


def test_standalone_large_volume(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "large-volume.img"))
    assert opener is not None
    with opener:
        assert opener.container_format() == "AMIGA_VOLUME"
        assert opener.read_member_bytes("HELLO.TXT") == HELLO.read_bytes()


def test_nested_rdb(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES.parent / "containers" / "nested.zip"))
    assert opener is not None
    with opener:
        rows = {r["path"]: r for r in opener.normalized_tree(
            recurse_containers={"RAW_DISK", "AMIGA_VOLUME", "FLOPPY_IMAGE", "ZIP"})}
        assert rows["dual.hdf/Partition 1 \u2014 Amiga DH0/HELLO.TXT"]["sha256"] == digest(HELLO)


def test_rdb_bad_checksum_is_not_a_valid_partition_table(peare_lib, tmp_path):
    data = bytearray((FIXTURES / "dual.hdf").read_bytes())
    data[8] ^= 1
    path = tmp_path / "bad-checksum.hdf"
    path.write_bytes(data)
    opener = peare_lib.open_file(str(path))
    if opener is not None:
        with opener:
            assert not any("Amiga DH" in row["path"] for row in opener.normalized_tree(
                recurse_containers=False))
