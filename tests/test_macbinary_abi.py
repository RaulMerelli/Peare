from pathlib import Path

_FIXTURES = Path(__file__).parent / "formats" / "macbinary" / "fixtures"


def test_macbinary_v1_preserves_data_fork_through_public_abi(peare_lib):
    sample = _FIXTURES / "macbinary-v1.bin"
    expected_data = b"MacBinary ABI test payload.\r"

    opener = peare_lib.open_file(str(sample))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    try:
        tree = opener.normalized_tree(include_resource_type=True)
        paths = {entry["path"] for entry in tree}
        assert opener.container_format() == "MAC_BINARY"
        assert {"Header", "Data Fork"} <= paths
        assert opener.read_member_bytes("Data Fork") == expected_data
        assert "Resource Fork" not in paths
    finally:
        opener.close()
