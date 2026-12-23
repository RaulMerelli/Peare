"""Read maxcso images through the public Opener ABI."""

import hashlib
from pathlib import Path
import shutil

import pytest

FORMATS = Path(__file__).resolve().parent / "formats"
FIXTURES = FORMATS / "cso" / "fixtures"
INPUTS = {
    "fixture-payload.txt": FORMATS / "isz" / "inputs" / "fixture-payload.txt",
    "store.bin": FORMATS / "xar" / "fixtures" / "store.bin",
}


@pytest.mark.parametrize("name,fmt", [
    ("cso1.cso", "CSO"), ("cso2-deflate.cso", "CSO"),
    ("cso2-lz4.cso", "CSO"), ("zso.zso", "ZSO"),
])
def test_cso_files(peare_lib, name, fmt, tmp_path):
    image = tmp_path / "no-extension"
    shutil.copyfile(FIXTURES / name, image)
    before = hashlib.sha256(image.read_bytes()).digest()
    opener = peare_lib.open_file(str(image))
    assert opener is not None, name
    with opener:
        assert opener.container_format() == fmt
        rows = opener.normalized_tree(recurse_containers=False)
        files = {Path(row["path"]).name for row in rows if not row.get("is_directory")}
        for member, source in INPUTS.items():
            assert member in files, rows
            assert opener.read_member_bytes(member) == source.read_bytes()
    assert hashlib.sha256(image.read_bytes()).digest() == before


@pytest.mark.parametrize("name", ["cso1.cso", "cso2-deflate.cso", "cso2-lz4.cso", "zso.zso"])
def test_cso_positioned_reads(peare_lib, name):
    from test_callback_source_abi import _find_resource

    opener = peare_lib.open_file(str(FIXTURES / name))
    assert opener is not None
    expected = INPUTS["store.bin"].read_bytes()
    with opener:
        resource, size = _find_resource(opener, "store.bin")
        try:
            assert size == len(expected)
            for offset in (0, 1, 2047, 3000):
                assert peare_lib.read_resource(resource, offset, 512) == expected[offset:offset + 512]
        finally:
            opener._L.peare_resource_destroy(resource)


def test_cso_iso9660_and_nested(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "iso9660.cso"))
    assert opener is not None
    with opener:
        assert opener.container_format() == "CSO"
        assert opener.read_member_bytes("fixture-payload.txt") == INPUTS["fixture-payload.txt"].read_bytes()
    opener = peare_lib.open_file(str(FIXTURES / "nested.zip"))
    assert opener is not None
    with opener:
        rows = {r["path"]: r for r in opener.normalized_tree(recurse_empty_containers_only=True)}
        assert rows["cso1.cso"]["format"] == "CSO"
        assert any(r["path"].endswith("fixture-payload.txt") for r in opener.normalized_tree())
