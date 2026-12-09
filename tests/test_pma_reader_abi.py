"""Verify native PMarc archives through the public Opener ABI."""

from pathlib import Path
import shutil

import pytest


FIXTURES = Path(__file__).parent / "formats" / "pma" / "fixtures"
CASES = (
    ("pmarc124-pm0.pma", "GPL-2.GZ", 6912,
     "839399ab34fc0c2319b850cbabd0fbd3b7dd79ee36453f8d3d44dc5a600ab1b1"),
    ("pmarc124-pm1.pma", "COPYING.TXT", 25284,
     "66875d5ccf1f362902a3a14fad934fcb69522cc2a2b4f5a84978fe2569c33e45"),
    ("pmarc2-pm2.pma", "GPL-2.", 18176,
     "891ff81846fa2544373b4eec884593050069973c9be6771ed279959721aee739"),
)


@pytest.mark.parametrize("filename, member, size, sha256", CASES)
def test_pmarc_methods_open_as_pma_and_match_payload_golden(
    peare_lib, tmp_path, filename, member, size, sha256
):
    fixture = FIXTURES / filename
    opener = peare_lib.open_file(str(fixture))
    assert opener is not None, fixture
    with opener:
        assert opener.container_format() == "PMA"
        rows = opener.normalized_tree(
            recurse_containers=False, include_resource_type=True
        )
    assert rows == [{
        "path": member,
        "size": size,
        "is_container": member.endswith(".GZ"),
        "format": "GZIP" if member.endswith(".GZ") else "PMA",
        "sha256": sha256,
        "resource_type": "PMA_FILE",
    }]

    renamed = tmp_path / "archive.bin"
    shutil.copyfile(fixture, renamed)
    opener = peare_lib.open_file(str(renamed))
    assert opener is not None, renamed
    with opener:
        assert opener.container_format() == "PMA"
