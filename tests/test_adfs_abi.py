"""Exercise ADFS detection and lazy file reads through the public Opener ABI."""

import hashlib
import shutil
from pathlib import Path

import pytest

ROOT = Path(__file__).parent / "formats" / "adfs" / "fixtures"
SMALL = Path(__file__).parent / "formats" / "apple_single" / "fixtures" / "sample-data.txt"
LARGE = SMALL.read_bytes() * 400
SMALL_HASH = hashlib.sha256(SMALL.read_bytes()).hexdigest()
LARGE_HASH = hashlib.sha256(LARGE).hexdigest()
HARD_LARGE_HASH = hashlib.sha256(SMALL.read_bytes() * 100000).hexdigest()


@pytest.mark.parametrize("name", (
    "s", "m", "l", "l-sequential", "d", "e", "f", "e-plus", "f-plus", "g", "g-plus",
    "hard-8mb",
))
def test_adfs_variants_and_nested_files(peare_lib, tmp_path, name):
    image = tmp_path / "image-without-extension"
    source = ROOT / ("hard-8mb.dat" if name == "hard-8mb" else f"{name}.adf")
    shutil.copyfile(source, image)
    opener = peare_lib.open_file(str(image))
    assert opener is not None
    with opener:
        assert opener.container_format() == "ADFS"
        rows = {item["path"]: item for item in opener.normalized_tree()}
        assert rows["LARGE"]["sha256"] == (HARD_LARGE_HASH if name == "hard-8mb" else LARGE_HASH)
        assert rows["SMALL"]["sha256"] == SMALL_HASH
        assert rows["DIR/DATA"]["sha256"] == SMALL_HASH
        if "DIR/MARK" in rows:
            assert rows["DIR/MARK"]["sha256"] == hashlib.sha256(b"marker").hexdigest()
        if name.endswith("plus"):
            assert rows["LongFilenameForBigDirectory"]["sha256"] == SMALL_HASH
            many = [path for path in rows if path.startswith("ManyNamedEntry")]
            assert len(many) == 90
            assert all(rows[path]["sha256"] == SMALL_HASH for path in many)
