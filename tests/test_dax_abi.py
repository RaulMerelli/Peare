"""Read independently generated DAX images through the public Opener ABI."""

import hashlib
from pathlib import Path
import shutil

import pytest

FORMATS = Path(__file__).resolve().parent / "formats"
FIXTURES = FORMATS / "dax" / "fixtures"
INPUTS = {
    "fixture-payload.txt": FORMATS / "isz" / "inputs" / "fixture-payload.txt",
    "store.bin": FORMATS / "xar" / "fixtures" / "store.bin",
}


@pytest.mark.parametrize("name", ["maxcso-v0.dax", "umdgen-v1-nc.dax"])
def test_dax_files(peare_lib, name, tmp_path):
    image = tmp_path / "no-extension"
    shutil.copyfile(FIXTURES / name, image)
    before = hashlib.sha256(image.read_bytes()).digest()
    opener = peare_lib.open_file(str(image))
    assert opener is not None, name
    with opener:
        assert opener.container_format() == "DAX"
        for member, source in INPUTS.items():
            assert opener.read_member_bytes(member) == source.read_bytes()
    assert hashlib.sha256(image.read_bytes()).digest() == before


@pytest.mark.parametrize("name", ["maxcso-v0.dax", "umdgen-v1-nc.dax"])
def test_dax_positioned_reads(peare_lib, name):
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
