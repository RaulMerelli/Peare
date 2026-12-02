import shutil
from pathlib import Path


_FIXTURES = Path(__file__).parent / "formats" / "quake_pak" / "fixtures"
_ARCHIVE = _FIXTURES / "quake-pak.pak"


def test_quake_pak_entries_are_read_through_public_abi(peare_lib):
    opener = peare_lib.open_file(str(_ARCHIVE))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    try:
        assert opener.container_format() == "QUAKE_PAK"
        assert opener.read_member_bytes("nested/repeated.txt") == (
            _FIXTURES / "payloads" / "repeated.txt"
        ).read_bytes()
        assert opener.read_member_bytes("payloads/empty.bin") == b""
    finally:
        opener.close()


def test_quake_pak_detection_uses_signature_not_extension(peare_lib, tmp_path):
    renamed = tmp_path / "archive.data"
    shutil.copyfile(_ARCHIVE, renamed)
    opener = peare_lib.open_file(str(renamed))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    try:
        assert opener.container_format() == "QUAKE_PAK"
    finally:
        opener.close()
