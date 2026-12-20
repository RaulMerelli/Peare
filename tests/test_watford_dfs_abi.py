"""Verify Watford DFS images and file reads through the public Opener ABI."""

import hashlib
import shutil
from pathlib import Path

import pytest

ROOT = Path(__file__).parent / "formats" / "watford_dfs"
SMALL = Path(__file__).parent / "formats" / "apple_single" / "fixtures" / "sample-data.txt"
LONG = Path(__file__).parents[1] / "docs" / "testing" / "EXT_WRITER_FEATURE_MATRIX.md"
PAYLOADS = {
    "SMALL": "8f691debcebb91b2eda80a507d300b25ef73233d4ec18fb0df2f1ebc9f9e7180",
    "LONG": "8a9c25b7106e87038062a9e0fb93b165a1803ef1de64ba78b9ff5861b4686d07",
}


@pytest.mark.parametrize("image", (
    "watford40.ssd", "watford80.ssd", "watford40-interleaved.dsd",
    "watford40-sequential.dsd", "watford80-interleaved.dsd",
    "watford80-sequential.dsd",
))
def test_watford_dfs_geometry_layout_and_files(peare_lib, image, tmp_path):
    renamed = tmp_path / "disk-image-without-extension"
    shutil.copyfile(ROOT / "fixtures" / image, renamed)
    opener = peare_lib.open_file(str(renamed))
    assert opener is not None
    with opener:
        assert opener.container_format() == "WATFORD_DFS"
        rows = {row["path"]: row for row in opener.normalized_tree()}
        assert rows["Drive 0/$/SMALL"]["sha256"] == PAYLOADS["SMALL"]
        assert rows["Drive 0/A/LONG"]["sha256"] == PAYLOADS["LONG"]
        if image.endswith(".dsd"):
            assert rows["Drive 2/$/SIDE2"]["sha256"] == hashlib.sha256(
                SMALL.read_bytes()[::-1]
            ).hexdigest()


def test_watford_dfs_reads_all_62_catalogue_entries(peare_lib):
    opener = peare_lib.open_file(str(ROOT / "fixtures" / "watford62.ssd"))
    assert opener is not None
    with opener:
        assert opener.container_format() == "WATFORD_DFS"
        rows = {row["path"]: row for row in opener.normalized_tree()}
        paths = [path for path in rows if path.startswith("Drive 0/$/")]
        assert len(paths) == 62
        expected = hashlib.sha256(SMALL.read_bytes()[:1]).hexdigest()
        assert all(rows[path]["sha256"] == expected for path in paths)
