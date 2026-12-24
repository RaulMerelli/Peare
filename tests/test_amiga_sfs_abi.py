"""Read independently formatted SFS0 and SFS2 volumes through the public ABI."""

import hashlib
from pathlib import Path
import shutil

import pytest

FIXTURES = Path(__file__).parent / "formats" / "amiga_sfs" / "fixtures"
PAYLOADS = Path(__file__).parent / "formats"


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


@pytest.mark.parametrize("filename", ["sfs0.hdf", "sfs2.hdf"])
def test_sfs_tree_and_file_bytes(peare_lib, tmp_path, filename):
    image = tmp_path / "volume-without-extension"
    shutil.copyfile(FIXTURES / filename, image)

    opener = peare_lib.open_file(str(image))
    assert opener is not None
    with opener:
        assert opener.container_format() == "AMIGA_VOLUME"
        rows = {row["path"]: row for row in opener.normalized_tree(
            recurse_containers={"AMIGA_VOLUME"})}
        hello = PAYLOADS / "dc42" / "payloads" / "HELLO.TXT"
        nested = PAYLOADS / "apple_single" / "fixtures" / "sample-data.txt"
        large = PAYLOADS / "jffs2" / "fixtures" / "plain.bin"
        empty = PAYLOADS / "narc" / "fixtures" / "payloads" / "empty.bin"
        assert rows["Nested"]["is_container"] is True
        for path, source in (("HELLO.TXT", hello),
                             ("empty.bin", empty),
                             ("Nested/second.txt", nested),
                             ("Nested/Large.bin", large)):
            assert rows[path]["size"] == source.stat().st_size
            if source.stat().st_size:
                assert rows[path]["sha256"] == digest(source)
            else:
                assert opener.read_member_bytes(path) == b""
        assert opener.read_member_bytes("HELLO.TXT") == hello.read_bytes()


def test_sfs2_inside_amiga_rdb(peare_lib, tmp_path):
    image = tmp_path / "rdb-with-sfs2"
    shutil.copyfile(FIXTURES / "sfs2-rdb.hdf", image)

    opener = peare_lib.open_file(str(image))
    assert opener is not None
    with opener:
        assert opener.container_format() == "RAW_DISK"
        rows = {row["path"]: row for row in opener.normalized_tree(
            recurse_containers={"AMIGA_VOLUME"})}
        path = "Partition 1 \u2014 Amiga DH0/Nested/second.txt"
        payload = PAYLOADS / "apple_single" / "fixtures" / "sample-data.txt"
        assert rows[path]["sha256"] == digest(payload)
