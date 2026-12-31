from pathlib import Path

from conftest import ROOT


SOURCE = ROOT / "tests" / "formats" / "wad" / "fixtures" / "e1m4.wad"
COMPRESSED = ROOT / "tests" / "formats" / "wad" / "fixtures" / "e1m4-jaguar-lzss.wad"


def test_jaguar_lzss_wad_preserves_lumps_through_public_abi(peare_lib):
    with peare_lib.open_file(str(SOURCE)) as original:
        expected = {
            row["path"]: (row["size"], row["sha256"])
            for row in original.normalized_tree(recurse_containers=False)
        }

    with peare_lib.open_file(str(COMPRESSED)) as compressed:
        assert compressed.container_format() == "WAD"
        actual = {
            row["path"]: (row["size"], row["sha256"])
            for row in compressed.normalized_tree(recurse_containers=False)
        }

    assert set(actual) == set(expected) | {"ENDOFWAD"}
    for path, payload in expected.items():
        assert actual[path] == payload, path
    assert actual["ENDOFWAD"] == (0, "")
