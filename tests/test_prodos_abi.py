"""Verify ProDOS images and fork reads through the public Opener ABI."""

import hashlib
import shutil
from pathlib import Path

import pytest

ROOT = Path(__file__).parent / "formats" / "prodos"
PAYLOADS = {
    "LARGE.TXT": "24894418bb6a3797cccf75cb7fd264de5bb7ea4735a78037342dc891096a09eb",
    "FORK/Data Fork": "8f691debcebb91b2eda80a507d300b25ef73233d4ec18fb0df2f1ebc9f9e7180",
    "FORK/Resource Fork": "ad3f61a078f9c4d3e45520983aff7ce94e9b6c25a63ac740c5bd01453c1eb17b",
    "NESTED/DEEP/README.txt": "8d2477e04a9be266c2bef0fe13e8e960ce87584116c1868826f666cc36ed524a",
    "NESTED/DEEP/ADDING...NER.md": "b2c56e91f59828dd052773f3c08027d9b0ba91126eb14eac80e49dccbd78a41d",
    "README.txt": "8d2477e04a9be266c2bef0fe13e8e960ce87584116c1868826f666cc36ed524a",
    "peare.s..le.txt/Data Fork": "8f691debcebb91b2eda80a507d300b25ef73233d4ec18fb0df2f1ebc9f9e7180",
    "peare.s..le.txt/Resource Fork": "ad3f61a078f9c4d3e45520983aff7ce94e9b6c25a63ac740c5bd01453c1eb17b",
}


@pytest.mark.parametrize("image", ("blocks.po", "sectors.do"))
def test_prodos_payloads_and_renamed_detection(peare_lib, image, tmp_path):
    source = ROOT / "fixtures" / image
    renamed = tmp_path / "volume-without-extension"
    shutil.copyfile(source, renamed)
    opener = peare_lib.open_file(str(renamed))
    assert opener is not None
    with opener:
        assert opener.container_format() == "PRODOS"
        rows = {r["path"]: r for r in opener.normalized_tree()}
        paths = (("LARGE.TXT", "FORK/Data Fork", "FORK/Resource Fork",
                  "NESTED/DEEP/README.txt", "NESTED/DEEP/ADDING...NER.md")
                 if image == "blocks.po" else
                 ("README.txt", "peare.s..le.txt/Data Fork",
                  "peare.s..le.txt/Resource Fork"))
        expected = {path: PAYLOADS[path] for path in paths}
        for path, digest in expected.items():
            assert rows[path]["sha256"] == digest


def test_prodos_tree_random_reads(peare_lib):
    from test_callback_source_abi import _find_resource

    opener = peare_lib.open_file(str(ROOT / "fixtures" / "blocks.po"))
    assert opener is not None
    with opener:
        entry, size = _find_resource(opener, "LARGE.TXT")
        try:
            data = peare_lib.read_resource(entry, 0, size)
            assert hashlib.sha256(data).hexdigest() == PAYLOADS["LARGE.TXT"]
            for offset in range(0, size, 7919):
                length = min(8197, size - offset)
                assert peare_lib.read_resource(entry, offset, length) == data[offset:offset + length]
        finally:
            peare_lib._lib.peare_resource_destroy(entry)


def test_prodos_extended_forks(peare_lib):
    opener = peare_lib.open_file(str(ROOT / "fixtures" / "blocks.po"))
    assert opener is not None
    with opener:
        rows = {r["path"]: r for r in opener.normalized_tree()}
        assert rows["FORK"]["is_container"]
        assert rows["FORK/Data Fork"]["size"] == 28
        assert rows["FORK/Resource Fork"]["size"] == 25


def test_prodos_nested_in_zip(peare_lib):
    opener = peare_lib.open_file(str(ROOT / "fixtures" / "nested.zip"))
    assert opener is not None
    with opener:
        rows = {r["path"]: r for r in opener.normalized_tree()}
        assert rows["blocks.po"]["format"] == "PRODOS"
        assert rows["blocks.po/FORK/Resource Fork"]["sha256"] == PAYLOADS[
            "FORK/Resource Fork"
        ]
        assert rows["blocks.po/NESTED/DEEP/README.txt"]["sha256"] == PAYLOADS[
            "NESTED/DEEP/README.txt"
        ]
