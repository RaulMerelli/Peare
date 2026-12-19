"""Check independent EROFS images through the public Opener ABI."""

import shutil
from pathlib import Path

import pytest

FIXTURES = Path(__file__).parent / "formats" / "erofs" / "fixtures"
HASHES = {
    "readme.txt": "cb26445c5ad58f77fbe608eb9cea38af725b8d5d1e79661553c8722e5f016d47",
    "nested/guide.md": "b2c56e91f59828dd052773f3c08027d9b0ba91126eb14eac80e49dccbd78a41d",
    "nested/archive.tar/README.md": "2709e7c6a379270a75fab71ccad78186e3487d9f3ae1afbca8890aaed080f54d",
}
LARGE_HASHES = {
    "README.md": HASHES["readme.txt"],
    "docs/SUPPORTED_FORMATS.md": "e998c02c4521db0b043c5be9a74f6a682d50c3988895e2ccb32f35e684241d4f",
    "src/opener/fs/Jffs2Reader.cpp": "2b6f1436957a13a091e7e09fccf99f56501633ca54c8b61db9feb3ac71a3e002",
    "docs/development/ADDING_OPENER.md": HASHES["nested/guide.md"],
    "docs/architecture/ARCHITECTURE.md": "220f2ffb9ae40dedfede9bc470f59cd09e4781a03f486e8cf880cc9adc9b9181",
}


@pytest.mark.parametrize("image", ("plain.erofs", "chunked.erofs", "deflate.erofs", "fragments.erofs",
                                   "lz4.erofs", "lzma.erofs", "zstd.erofs", "lz4-fragments.erofs",
                                   "lz4-48bit.erofs", "legacy.erofs", "dedupe.erofs", "metabox.erofs",
                                   "smallblocks.erofs"))
def test_erofs_payloads(peare_lib, tmp_path, image):
    renamed = tmp_path / "volume.dat"
    shutil.copyfile(FIXTURES / image, renamed)
    opener = peare_lib.open_file(str(renamed))
    assert opener is not None
    with opener:
        assert opener.container_format() == "EROFS"
        rows = {row["path"]: row for row in opener.normalized_tree()}
        for path, digest in HASHES.items():
            assert rows[path]["sha256"] == digest


@pytest.mark.parametrize("image", ("large-compact.erofs", "large-full.erofs", "large-fragments.erofs"))
def test_erofs_large_payloads(peare_lib, image):
    opener = peare_lib.open_file(str(FIXTURES / image))
    assert opener is not None
    with opener:
        rows = {row["path"]: row for row in opener.normalized_tree(recurse_empty_containers_only=True)}
        for path, digest in LARGE_HASHES.items():
            assert rows[path]["sha256"] == digest


def test_erofs_external_device(peare_lib):
    from test_callback_source_abi import CallbackSource, _open_parts

    directory = FIXTURES.parent / "devices"
    sources = [CallbackSource(peare_lib, directory / name, mode="bulk")
               for name in ("external.erofs", "external.blob")]
    try:
        status, opener = _open_parts(peare_lib, sources)
        assert status == 0 and opener is not None
        with opener:
            rows = {row["path"]: row for row in opener.normalized_tree(recurse_empty_containers_only=True)}
            assert rows["readme.txt"]["sha256"] == HASHES["readme.txt"]
            assert rows["nested/guide.md"]["sha256"] == HASHES["nested/guide.md"]
    finally:
        for source in sources:
            peare_lib._lib.peare_source_destroy(source.handle)


@pytest.mark.parametrize("container", ("nested.tar", "nested.zip"))
def test_erofs_nested_image(peare_lib, container):
    opener = peare_lib.open_file(str(FIXTURES.parent / "containers" / container))
    assert opener is not None
    with opener:
        rows = {row["path"]: row for row in opener.normalized_tree()}
        assert rows["plain.erofs"]["format"] == "EROFS"
        assert rows["plain.erofs/nested/guide.md"]["sha256"] == HASHES["nested/guide.md"]


@pytest.mark.parametrize("image", ("lz4.erofs", "lzma.erofs", "zstd.erofs", "large-fragments.erofs"))
def test_erofs_positioned_reads(peare_lib, image):
    import hashlib
    from test_callback_source_abi import _find_resource

    name = "README.md" if image.startswith("large-") else "readme.txt"
    opener = peare_lib.open_file(str(FIXTURES / image))
    assert opener is not None
    with opener:
        resource, size = _find_resource(opener, name)
        try:
            data = peare_lib.read_resource(resource, 0, size)
            assert hashlib.sha256(data).hexdigest() == HASHES["readme.txt"]
            for offset in range(0, size, 997):
                length = min(4099, size - offset)
                assert peare_lib.read_resource(resource, offset, length) == data[offset:offset + length]
        finally:
            peare_lib._lib.peare_resource_destroy(resource)


def test_erofs_missing_device_does_not_return_fabricated_data(peare_lib):
    from test_callback_source_abi import _find_resource

    opener = peare_lib.open_file(str(FIXTURES.parent / "devices" / "external.erofs"))
    assert opener is not None
    with opener:
        resource, size = _find_resource(opener, "readme.txt")
        try:
            try:
                data = peare_lib.read_resource(resource, 0, size)
            except RuntimeError:
                data = b""
            assert len(data) < size
        finally:
            peare_lib._lib.peare_resource_destroy(resource)
