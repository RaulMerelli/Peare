"""Read an independently formatted PFS3 volume through the public ABI."""

import hashlib
from pathlib import Path
import shutil

FIXTURE = Path(__file__).parent / "formats" / "amiga_pfs3" / "fixtures" / "basic-pfs3.hdf"
PAYLOADS = Path(__file__).parent / "formats"


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def test_pfs3_tree_and_file_bytes(peare_lib, tmp_path):
    image = tmp_path / "pfs-volume-without-extension"
    shutil.copyfile(FIXTURE, image)

    opener = peare_lib.open_file(str(image))
    assert opener is not None
    with opener:
        assert opener.container_format() == "AMIGA_VOLUME"
        rows = {row["path"]: row for row in opener.normalized_tree(
            recurse_containers={"AMIGA_VOLUME"})}
        assert rows["Nested"]["is_container"] is True
        hello = PAYLOADS / "dc42" / "payloads" / "HELLO.TXT"
        nested = PAYLOADS / "apple_single" / "fixtures" / "sample-data.txt"
        large = PAYLOADS / "jffs2" / "fixtures" / "plain.bin"
        for path, source in (("HELLO.TXT", hello),
                             ("Nested/second.txt", nested),
                             ("Nested/Large.bin", large)):
            assert rows[path]["size"] == source.stat().st_size
            assert rows[path]["sha256"] == digest(source)
        assert opener.read_member_bytes("HELLO.TXT") == hello.read_bytes()
