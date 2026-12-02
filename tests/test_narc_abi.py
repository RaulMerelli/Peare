import shutil
from pathlib import Path


_FIXTURES = Path(__file__).parent / "formats" / "narc" / "fixtures"
_LITTLE = _FIXTURES / "narc-little-endian.narc"


def test_narc_named_files_and_empty_file_are_read_through_public_abi(peare_lib):
    opener = peare_lib.open_file(str(_LITTLE))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    try:
        assert opener.container_format() == "NARC"
        assert opener.read_member_bytes("root.txt") == (
            _FIXTURES / "payloads" / "root.txt"
        ).read_bytes()
        assert opener.read_member_bytes("nested/leaf.txt") == (
            _FIXTURES / "payloads" / "leaf.txt"
        ).read_bytes()
        assert opener.read_member_bytes("nested/empty.bin") == b""
        rows = {entry["path"]: entry for entry in opener.normalized_tree()}
        assert not rows["root.txt"]["is_container"]
        assert not rows["nested/leaf.txt"]["is_container"]
    finally:
        opener.close()


def test_narc_big_endian_beginning_is_detected_and_read(peare_lib):
    opener = peare_lib.open_file(str(_FIXTURES / "narc-big-endian.narc"))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    try:
        assert opener.container_format() == "NARC"
        assert opener.read_member_bytes("nested/leaf.txt") == (
            _FIXTURES / "payloads" / "leaf.txt"
        ).read_bytes()
    finally:
        opener.close()


def test_narc_without_filename_entries_gets_stable_ids(peare_lib):
    opener = peare_lib.open_file(str(_FIXTURES / "narc-no-names.narc"))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    try:
        assert opener.container_format() == "NARC"
        assert opener.read_member_bytes("file_0000") == (
            _FIXTURES / "payloads" / "root.txt"
        ).read_bytes()
        assert opener.read_member_bytes("file_0001") == (
            _FIXTURES / "payloads" / "leaf.txt"
        ).read_bytes()
    finally:
        opener.close()


def test_narc_detection_uses_content_not_extension(peare_lib, tmp_path):
    renamed = tmp_path / "sample.data"
    shutil.copyfile(_LITTLE, renamed)
    opener = peare_lib.open_file(str(renamed))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    try:
        assert opener.container_format() == "NARC"
    finally:
        opener.close()
