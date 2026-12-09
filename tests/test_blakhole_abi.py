import pytest

from conftest import ROOT


FIXTURES = ROOT / "tests" / "formats" / "blakhole" / "fixtures"
EXPECTED = {
    "nested/child.txt": (
        99,
        "765c7ed5f40e851c954210db504efe26650e62d6394e1144f2a95d0b378a09dd",
    ),
    "root.txt": (
        116,
        "d1f14a08ead16f9467098fd01a5d0bf024dccc61cad65a0e3490e88c4b059761",
    ),
}


def _file_rows(opener):
    return {
        row["path"]: row
        for row in opener.normalized_tree(
            recurse_containers=False, include_resource_type=True
        )
        if row["resource_type"] == "BLAKHOLE_FILE"
    }


def _assert_expected_files(opener):
    rows = _file_rows(opener)
    assert set(rows) == set(EXPECTED)
    assert {
        path: (row["size"], row["sha256"])
        for path, row in rows.items()
    } == EXPECTED


def test_blakhole_independent_stored_and_deflate_fixtures(peare_lib):
    for name in ("stored.bh", "deflate.bh"):
        sample = FIXTURES / name
        opener = peare_lib.open_file(str(sample))
        assert opener is not None, name
        with opener:
            assert opener.container_format() == "BLAKHOLE"
            _assert_expected_files(opener)
            directories = [
                row["path"]
                for row in opener.normalized_tree(
                    recurse_containers=False, include_resource_type=True
                )
                if row["resource_type"] == "BLAKHOLE_DIR"
            ]
            assert directories == ["nested"]


@pytest.mark.parametrize("name", ("encrypted-stored.bh", "encrypted-deflate.bh"))
def test_blakhole_password_protected_fixtures(peare_lib, name):
    sample = FIXTURES / name
    for password in (None, "wrong-password"):
        opener = peare_lib.open_file(str(sample), password=password)
        assert opener is not None
        with opener:
            assert opener.container_format() == "BLAKHOLE"
            assert all(not row["sha256"] for row in _file_rows(opener).values())

    opener = peare_lib.open_file(str(sample), password="bhfixture")
    assert opener is not None
    with opener:
        assert opener.container_format() == "BLAKHOLE"
        _assert_expected_files(opener)
