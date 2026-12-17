"""Read independently generated LittleFS images through the public Opener ABI."""

import ctypes as C
import shutil
from pathlib import Path

import pytest
from peare_opener import _Context

FIXTURES = Path(__file__).parent / "formats" / "littlefs" / "fixtures"
README_HASH = "cb26445c5ad58f77fbe608eb9cea38af725b8d5d1e79661553c8722e5f016d47"
GUIDE_HASH = "b2c56e91f59828dd052773f3c08027d9b0ba91126eb14eac80e49dccbd78a41d"
TAR_HASH = "1f112d44bbd51ab456974393974255b2f69fd99c2441523b6e3e946f33ae18bc"


@pytest.mark.parametrize("image,split", [("compact.lfs", False), ("legacy-2.0.lfs", False),
                                         ("split-1024.lfs", True), ("legacy-1.1.lfs", False),
                                         ("legacy-1.1-split.lfs", True), ("legacy-v1.0-tool.lfs", False)])
def test_littlefs_payloads(peare_lib, image, split):
    opener = peare_lib.open_file(str(FIXTURES / image))
    assert opener is not None
    with opener:
        assert opener.container_format() == "LITTLEFS"
        rows = opener.normalized_tree(recurse_empty_containers_only=True)
        actual = {row["path"]: row["sha256"] for row in rows if row["size"] > 0}
        expected = {"readme.txt": README_HASH, "nested/guide.md": GUIDE_HASH,
                    "nested/archive.tar": TAR_HASH}
        if split:
            expected.update({f"many/item-{i:03}.txt": README_HASH for i in range(1, 41)})
        assert actual == expected
        assert {row["path"] for row in rows if row["is_container"] and not row["size"]} == (
            {"nested", "many"} if split else {"nested"})


def test_littlefs_updated_metadata(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "updates.lfs"))
    assert opener is not None
    with opener:
        rows = opener.normalized_tree(recurse_empty_containers_only=True)
        assert {row["path"] for row in rows} == {
            "new", "new/empty.txt", "new/moved.txt", "old", "old/short.txt"}
        assert next(row for row in rows if row["path"] == "new/moved.txt")["sha256"] == GUIDE_HASH
        assert next(row for row in rows if row["path"] == "old/short.txt")["sha256"] == (
            "bf419a3002406d6577ebb2111ce580a7a3bfd83ef9734a28740075bf7d08c0f9")


def test_littlefs_interrupted_rename(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "rename-in-progress.lfs"))
    assert opener is not None
    with opener:
        rows = opener.normalized_tree(recurse_empty_containers_only=True)
        assert {row["path"] for row in rows} == {"new", "new/moved.txt", "old"}
        assert next(row for row in rows if row["path"] == "new/moved.txt")["sha256"] == README_HASH


def test_littlefs_erased_primary_metadata(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "erased-primary.lfs"))
    assert opener is not None
    with opener:
        assert opener.container_format() == "LITTLEFS"
        assert opener.read_member_bytes("a.txt") == b"revision 82"


def test_littlefs_unicode_and_inline_data(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "unicode-1536.lfs"))
    assert opener is not None
    with opener:
        rows = {row["path"]: row for row in opener.normalized_tree(recurse_empty_containers_only=True)}
        assert set(rows) == {"caf\u00e9", "caf\u00e9/\u03bb.txt", "tiny.txt"}
        assert rows["caf\u00e9/\u03bb.txt"]["sha256"] == README_HASH
        assert opener.read_member_bytes("tiny.txt") == b"abc"


def test_littlefs_nested_images(peare_lib):
    image = FIXTURES.parent / "containers" / "nested.tar"
    opener = peare_lib.open_file(str(image))
    assert opener is not None
    with opener:
        rows = {row["path"]: row for row in opener.normalized_tree()}
        assert rows["compact.lfs"]["format"] == "LITTLEFS"
        assert rows["compact.lfs/nested/guide.md"]["sha256"] == GUIDE_HASH
        assert rows["erased-primary.lfs"]["format"] == "LITTLEFS"
        assert rows["erased-primary.lfs/a.txt"]["sha256"] == (
            "4f266801b5cab2743f1ca629425290708906bdc8ef34e3e7ef29cdf17ac8ae66")


@pytest.mark.parametrize("image", ["legacy-v1.0-tool.lfs", "legacy-1.1.lfs", "compact.lfs"])
def test_littlefs_detection_without_extension(peare_lib, tmp_path, image):
    renamed = tmp_path / "volume.bin"
    shutil.copyfile(FIXTURES / image, renamed)
    opener = peare_lib.open_file(str(renamed))
    assert opener is not None
    with opener:
        assert opener.container_format() == "LITTLEFS"
        assert opener.read_member_bytes("readme.txt") is not None


def test_littlefs_positioned_reads(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "split-1024.lfs"))
    assert opener is not None
    lib = peare_lib._lib
    with opener:
        for folder in range(opener.folder_count()):
            for index in range(opener.resource_count(folder)):
                resource = C.c_void_p()
                assert lib.peare_opener_open_resource_at(opener._h, folder, index, C.byref(resource)) == 0
                try:
                    context = _Context()
                    assert lib.peare_resource_get_context(resource, C.byref(context)) == 0
                    name = context.identifier_utf8.to_bytes().decode("utf-8")
                    lib.peare_resource_context_free(C.byref(context))
                    if name != "readme.txt":
                        continue
                    data = peare_lib.read_resource(resource, 0, 10000)
                    assert len(data) == 4949
                    for offset in (0, 1, 1019, 1024, 2047, 3072, 4095, 4900, 4949):
                        assert peare_lib.read_resource(resource, offset, 127) == data[offset:offset + 127]
                    return
                finally:
                    lib.peare_resource_destroy(resource)
    pytest.fail("readme.txt not found")
