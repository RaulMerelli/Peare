import shutil
from pathlib import Path


_FIXTURE = Path(__file__).parent / "formats" / "binhex" / "fixtures" / "binhex-4.0.hqx"
_EXPECTED_DATA = b"MacBinary ABI test payload.\n"


def test_binhex_4_file_preserves_data_fork_through_public_abi(peare_lib):
    opener = peare_lib.open_file(str(_FIXTURE))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    try:
        tree = opener.normalized_tree(include_resource_type=True)
        paths = {entry["path"] for entry in tree}
        assert opener.container_format() == "BINHEX"
        assert {"Header", "Data Fork"} <= paths
        assert opener.read_member_bytes("Data Fork") == _EXPECTED_DATA
        assert "Resource Fork" not in paths
    finally:
        opener.close()


def test_binhex_4_detection_uses_content_not_extension(peare_lib, tmp_path):
    renamed = tmp_path / "sample.data"
    shutil.copyfile(_FIXTURE, renamed)
    opener = peare_lib.open_file(str(renamed))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    try:
        assert opener.container_format() == "BINHEX"
        assert opener.read_member_bytes("Data Fork") == _EXPECTED_DATA
    finally:
        opener.close()


def test_binhex_4_resource_fork_is_exposed_independently(peare_lib):
    fixtures = _FIXTURE.parent
    opener = peare_lib.open_file(str(fixtures / "binhex-4.0-resource.hqx"))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    try:
        tree = opener.normalized_tree(include_resource_type=True)
        paths = {entry["path"] for entry in tree}
        assert opener.container_format() == "BINHEX"
        assert {"Header", "Resource Fork"} <= paths
        assert "Data Fork" not in paths
        assert opener.read_member_bytes("Resource Fork") == (fixtures / "sample-data.txt").read_bytes()
    finally:
        opener.close()


def test_binhex_4_run_length_encoded_data_is_exact(peare_lib):
    fixtures = _FIXTURE.parent
    opener = peare_lib.open_file(str(fixtures / "binhex-4.0-rle.hqx"))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    try:
        assert opener.container_format() == "BINHEX"
        assert opener.read_member_bytes("Data Fork") == (fixtures / "rle-input.txt").read_bytes()
    finally:
        opener.close()


def test_binhex_4_accepts_empty_forks(peare_lib):
    sample = _FIXTURE.parent / "binhex-4.0-empty.hqx"
    opener = peare_lib.open_file(str(sample))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    try:
        tree = opener.normalized_tree(include_resource_type=True)
        assert opener.container_format() == "BINHEX"
        assert {entry["path"] for entry in tree} == {"Header"}
    finally:
        opener.close()
