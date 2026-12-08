import hashlib
import json
import os
import shutil

import pytest

from conftest import ROOT


FIXTURES = ROOT / "tests" / "formats" / "ace" / "fixtures"
SAMPLE = FIXTURES / "winappdbg-v1.6-solid.ace"
MANIFEST = FIXTURES / "winappdbg-v1.6-solid.manifest.json"


def test_ace_fixture_matches_independent_extraction(peare_lib):
    assert hashlib.sha256(SAMPLE.read_bytes()).hexdigest() == (
        "fd02926ad3503281032d6438d22e669b10373085cfdd82c49a909abb2b9ffd18"
    )
    expected = {
        item["path"].replace("\\", "/"): (item["size"], item["sha256"])
        for item in json.loads(MANIFEST.read_text(encoding="utf-8"))
    }
    with peare_lib.open_file(str(SAMPLE)) as opener:
        assert opener.container_format() == "ACE"
        rows = opener.normalized_tree(recurse_containers=False)
        actual = {
            row["path"]: (
                row["size"],
                row["sha256"] or hashlib.sha256(b"").hexdigest(),
            )
            for row in rows
        }
    assert actual == expected
    assert len(actual) == 268


def test_ace_is_detected_by_content(peare_lib, tmp_path):
    sample = tmp_path / "archive.bin"
    shutil.copyfile(SAMPLE, sample)
    with peare_lib.open_file(str(sample)) as opener:
        assert opener.container_format() == "ACE"
        assert len(opener.normalized_tree(recurse_containers=False)) == 268


def test_ace_cp437_filename_sample_when_configured(peare_lib):
    sample = os.environ.get("PEARE_ACE_CP437_SAMPLE")
    if not sample:
        pytest.skip("No local CP437 ACE sample configured")
    with peare_lib.open_file(sample) as opener:
        assert opener.container_format() == "ACE"
        rows = opener.normalized_tree(recurse_containers=False)
        file_rows = [row for row in rows if row["size"]]
        assert [(row["path"], row["sha256"]) for row in file_rows] == [
            ("caf\u00e9.txt", "29acbd14ec3622e53ec1d96e5ea141d4602c41bea294531bc893333ba2d11e1c")
        ]
