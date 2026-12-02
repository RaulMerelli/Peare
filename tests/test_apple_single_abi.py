import struct
from pathlib import Path

import pytest


_MAGIC = 0x00051600
_FIXTURES = Path(__file__).parent / "formats" / "apple_single" / "fixtures"


def _header(version, entry_count):
    return struct.pack(">II16sH", _MAGIC, version, bytes(16), entry_count)


@pytest.mark.parametrize("data", [
    _header(0x00020000, 1),
    _header(0x00020000, 1) + struct.pack(">III", 0, 38, 0),
    _header(0x00020000, 1) + struct.pack(">III", 1, 38, 1),
    _header(0x00030000, 0),
])
def test_apple_single_invalid_inputs_fail_through_public_abi(peare_lib, tmp_path, data):
    path = tmp_path / "invalid.as"
    path.write_bytes(data)

    opener = peare_lib.open_file(str(path))

    assert opener is None
    assert peare_lib.last_open_status != 0


@pytest.mark.parametrize("version", ["v1", "v2"])
def test_apple_single_preserves_forks_from_independent_samples(peare_lib, version):
    sample = _FIXTURES / f"apple-single-{version}.as"
    expected_data = (_FIXTURES / "sample-data.txt").read_bytes()
    expected_resource = (_FIXTURES / "sample-resource.txt").read_bytes()

    opener = peare_lib.open_file(str(sample))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    try:
        tree = opener.normalized_tree(include_resource_type=True)
        assert opener.container_format() == "APPLE_SINGLE"
        assert {entry["path"] for entry in tree} >= {"Data Fork", "Resource Fork"}
        assert all(entry["resource_type"] == "APPLE_SINGLE_ENTRY" for entry in tree)
        assert opener.read_member_bytes("Data Fork") == expected_data
        assert opener.read_member_bytes("Resource Fork") == expected_resource
        if version == "v1":
            assert "File Info" in {entry["path"] for entry in tree}
        else:
            assert "File Dates Info" in {entry["path"] for entry in tree}
    finally:
        opener.close()
