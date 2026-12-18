"""Read independently generated JFFS2 images through the public Opener ABI."""

import shutil
from pathlib import Path

import pytest

FIXTURES = Path(__file__).parent / "formats" / "jffs2" / "fixtures"
IMAGES = ("little.bin", "big-rtime.bin", "plain.bin", "lzo.bin")
HASHES = {
    "readme.txt": "cb26445c5ad58f77fbe608eb9cea38af725b8d5d1e79661553c8722e5f016d47",
    "nested/guide.md": "b2c56e91f59828dd052773f3c08027d9b0ba91126eb14eac80e49dccbd78a41d",
    "nested/archive.tar": "1f112d44bbd51ab456974393974255b2f69fd99c2441523b6e3e946f33ae18bc",
}


@pytest.mark.parametrize("image", IMAGES)
def test_jffs2_payloads(peare_lib, image):
    opener = peare_lib.open_file(str(FIXTURES / image))
    assert opener is not None
    with opener:
        assert opener.container_format() == "JFFS2"
        rows = {row["path"]: row for row in opener.normalized_tree(recurse_empty_containers_only=True)}
        for name, digest in HASHES.items():
            assert rows[name]["sha256"] == digest


@pytest.mark.parametrize("image", IMAGES)
def test_jffs2_detection_without_extension(peare_lib, tmp_path, image):
    renamed = tmp_path / "volume.dat"
    shutil.copyfile(FIXTURES / image, renamed)
    opener = peare_lib.open_file(str(renamed))
    assert opener is not None
    with opener:
        assert opener.container_format() == "JFFS2"
        rows = {row["path"]: row for row in opener.normalized_tree(recurse_empty_containers_only=True)}
        assert rows["nested/guide.md"]["sha256"] == HASHES["nested/guide.md"]


def test_jffs2_incremental(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "incremental.bin"))
    assert opener is not None
    with opener:
        rows = {row["path"]: row for row in opener.normalized_tree(recurse_empty_containers_only=True)}
        assert rows["readme.txt"]["sha256"] == HASHES["nested/guide.md"]
        assert rows["guide.md"]["sha256"] == HASHES["nested/guide.md"]
        assert rows["archive.tar"]["sha256"] == HASHES["nested/archive.tar"]


def test_jffs2_nested_image(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES.parent / "containers" / "nested.tar"))
    assert opener is not None
    with opener:
        rows = {row["path"]: row for row in opener.normalized_tree()}
        assert rows["little.bin"]["format"] == "JFFS2"
        assert rows["little.bin/nested/guide.md"]["sha256"] == HASHES["nested/guide.md"]


def test_jffs2_device_nodes(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "devices.bin"))
    assert opener is not None
    with opener:
        rows = {row["path"]: row for row in opener.normalized_tree(recurse_empty_containers_only=True)}
        assert rows["nested/guide.md"]["sha256"] == HASHES["nested/guide.md"]
        assert "dev/null" in rows
        assert "dev/zero" in rows
