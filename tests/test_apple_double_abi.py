from pathlib import Path

_FIXTURES = Path(__file__).parent / "formats" / "apple_double" / "fixtures"


import pytest


@pytest.mark.parametrize("version", ["v1", "v2"])
def test_apple_double_preserves_embedded_resource_fork(peare_lib, version):
    sample = _FIXTURES / f"apple-double-{version}.ad"
    expected_resource = (_FIXTURES / "sample-resource.txt").read_bytes()

    opener = peare_lib.open_file(str(sample))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    try:
        tree = opener.normalized_tree(include_resource_type=True)
        paths = {entry["path"] for entry in tree}
        assert opener.container_format() == "APPLE_DOUBLE"
        assert "Resource Fork" in paths
        assert "Data Fork" not in paths
        assert all(entry["resource_type"] == "APPLE_DOUBLE_ENTRY" for entry in tree)
        assert opener.read_member_bytes("Resource Fork") == expected_resource
    finally:
        opener.close()
