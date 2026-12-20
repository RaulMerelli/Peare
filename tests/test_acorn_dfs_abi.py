"""Verify Acorn DFS images and file reads through the public Opener ABI."""

import hashlib
import shutil
from pathlib import Path

import pytest

ROOT = Path(__file__).parent / "formats" / "acorn_dfs"
SMALL = Path(__file__).parent / "formats" / "apple_single" / "fixtures" / "sample-data.txt"
LONG = Path(__file__).parents[1] / "docs" / "testing" / "EXT_WRITER_FEATURE_MATRIX.md"
PAYLOADS = {
    "SMALL": "8f691debcebb91b2eda80a507d300b25ef73233d4ec18fb0df2f1ebc9f9e7180",
    "LONG": "8a9c25b7106e87038062a9e0fb93b165a1803ef1de64ba78b9ff5861b4686d07",
}


@pytest.mark.parametrize("image", (
    "dfs40.ssd", "dfs80.ssd", "dfs40-interleaved.dsd", "dfs40-sequential.dsd",
    "dfs80-interleaved.dsd", "dfs80-sequential.dsd", "dfs31.ssd",
))
def test_acorn_dfs_geometry_layout_and_catalog(peare_lib, image, tmp_path):
    renamed = tmp_path / "disk-image-without-extension"
    shutil.copyfile(ROOT / "fixtures" / image, renamed)
    opener = peare_lib.open_file(str(renamed))
    assert opener is not None
    with opener:
        assert opener.container_format() == "ACORN_DFS"
        rows = {row["path"]: row for row in opener.normalized_tree()}
        if image == "dfs31.ssd":
            files = [path for path in rows if path.startswith("Drive 0/$/")]
            assert len(files) == 31
            assert all(rows[path]["sha256"] == PAYLOADS["SMALL"] for path in files)
        else:
            assert rows["Drive 0/$/SMALL"]["sha256"] == PAYLOADS["SMALL"]
            assert rows["Drive 0/A/LONG"]["sha256"] == PAYLOADS["LONG"]
        if image.endswith(".dsd"):
            assert rows["Drive 2/$/SIDE2"]["sha256"] == hashlib.sha256(
                SMALL.read_bytes()[::-1]
            ).hexdigest()
