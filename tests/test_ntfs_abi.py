"""Exercise NTFS file and alternate-stream reads through the public Opener ABI."""

from pathlib import Path

import pytest


SAMPLE = Path(__file__).parent / "formats" / "ntfs" / "fixtures" / "dftt-ntfs-keyword.dd"


@pytest.mark.parametrize(("resource", "marker"), (
    ("file-r-3.dat:here", b"r-fads"),
    ("file-n-5.dat:here", b"n-fads"),
    ("dir-r-4:there", b"r-dads"),
    ("dir-n-6:there", b"n-dads"),
))
def test_ntfs_alternate_data_streams_are_listed_and_read(peare_lib, resource, marker):
    with peare_lib.open_file(str(SAMPLE)) as opener:
        assert opener.container_format() == "NTFS"
        rows = {item["path"]: item for item in opener.normalized_tree()}
        assert resource in rows
        data = opener.read_member_bytes(resource)
        assert marker in data


def test_ntfs_default_stream_remains_unchanged(peare_lib):
    with peare_lib.open_file(str(SAMPLE)) as opener:
        rows = {item["path"]: item for item in opener.normalized_tree()}
        assert "file-r-3.dat" in rows
        assert "file-r-3.dat:here" in rows
        assert rows["file-r-3.dat"]["sha256"] != rows["file-r-3.dat:here"]["sha256"]
        data = opener.read_member_bytes("file-r-3.dat")
        assert len(data) == rows["file-r-3.dat"]["size"]
