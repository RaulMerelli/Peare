import hashlib
from pathlib import Path

from conftest import ROOT


SOURCE = ROOT / "tests" / "formats" / "wad" / "fixtures" / "e1m4.wad"
COMPRESSED = ROOT / "tests" / "formats" / "wad" / "fixtures" / "doom64-n64-assets.wad"


def test_doom64_n64_asset_codecs_decode_through_public_abi(peare_lib):
    with peare_lib.open_file(str(COMPRESSED)) as wad:
        assert wad.container_format() == "WAD"
        actual = {
            row["path"]: (row["size"], row["sha256"])
            for row in wad.normalized_tree(recurse_containers=False)
        }

    expected_payload = (SOURCE.stat().st_size, hashlib.sha256(SOURCE.read_bytes()).hexdigest())
    assert set(actual) == {"MAP01", "DEMO1", "T_START", "TEXTEST", "T_END", "TITLEPIC"}
    for name in ("MAP01", "DEMO1", "TEXTEST", "TITLEPIC"):
        assert actual[name] == expected_payload, name
    assert {"T_START", "T_END"}.issubset(actual)
