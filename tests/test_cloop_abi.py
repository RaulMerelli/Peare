"""Read independently generated cloop images through the public C ABI."""

from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import pytest

from test_callback_source_abi import _find_resource

FORMATS = Path(__file__).resolve().parent / "formats"
CLOOP = FORMATS / "cloop"
MINIX = FORMATS / "minix" / "fixtures"


@pytest.mark.parametrize("image,source", (
    ("legacy32.cloop", "v1-30.img"),
    ("modern64.cloop", "v2-14.img"),
))
def test_cloop_disk_payload_and_positioned_reads(peare_lib, image, source):
    original = (MINIX / source).read_bytes()
    expected = original + bytes(3 * 49152 - len(original))
    opener = peare_lib.open_file(str(CLOOP / "fixtures" / image))
    assert opener is not None
    with opener:
        assert opener.container_format() == "CLOOP"
        assert opener.read_member_bytes("Whole disk") == expected
        resource, size = _find_resource(opener, "Whole disk")
        try:
            assert size == len(expected)
            offsets = (0, 511, 49151, 49152, 98300, 98304, size - 519)
            def check(offset):
                assert peare_lib.read_resource(resource, offset, 519) == expected[offset:offset + 519]
            with ThreadPoolExecutor(max_workers=4) as workers:
                list(workers.map(check, offsets * 3))
            assert peare_lib.read_resource(resource, size, 1) == b""
        finally:
            opener._L.peare_resource_destroy(resource)


def test_cloop_nested_in_zip(peare_lib):
    opener = peare_lib.open_file(str(CLOOP / "cases" / "nested.zip"))
    assert opener is not None
    with opener:
        rows = {row["path"]: row for row in opener.normalized_tree(recurse_empty_containers_only=True)}
        assert rows["modern64.cloop"]["format"] == "CLOOP"
        assert any(row["format"] == "MINIX" and row["path"].endswith("readme.txt")
                   for row in opener.normalized_tree())
