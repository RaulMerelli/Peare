import hashlib
import shutil
import subprocess
import zipfile

from conftest import ROOT


FIXTURES = ROOT / "tests" / "formats" / "unreal-pak" / "fixtures"
ENCRYPTED_FIXTURES = FIXTURES / "encrypted"
SAMPLES = (
    "v0-unknown.pak",
    "v1.pak",
    "v2.pak",
    "v3-store.pak",
    "v3-gzip.pak",
    "v3-zlib.pak",
    "v4.pak",
    "v5.pak",
    "v6.pak",
    "v7.pak",
    "v8a-store.pak",
    "v8a-zlib.pak",
    "v8b-store.pak",
    "v9-classic-index.pak",
    "v10-zlib.pak",
    "v11-lz4.pak",
    "v11-store.pak",
    "v11-zlib.pak",
    "v11-zstd.pak",
    "encrypted/v11-encrypted-index-and-data.pak",
    "encrypted/v11-encrypted-compressed.pak",
)
AES_KEY_HEX = "aes:94d25bc3aeb420e0be914edc9d5435a1eaab5f2864e09e94019ac205b727a7de"
AES_KEY_BASE64 = "aes:lNJbw660IOC+kU7cnVQ1oeqrXyhk4J6UAZrCBbcnp94="
EXPECTED = {
    "README.txt": ROOT / "tests" / "formats" / "7z" / "fixtures" / "README.md",
    "Nested/README.txt": ROOT / "tests" / "formats" / "tar" / "fixtures" / "README.md",
}


def test_unreal_pak_fixture_git_attributes_preserve_bytes():
    paths = [path.relative_to(ROOT).as_posix() for path in FIXTURES.rglob("*.pak")]
    output = subprocess.check_output(
        ["git", "check-attr", "text", "--", *paths], cwd=ROOT, text=True)
    assert len(paths) == len(output.splitlines())
    assert all(line.endswith(": text: unset") for line in output.splitlines())
    for source in EXPECTED.values():
        result = subprocess.check_output(
            ["git", "check-attr", "eol", "--", source.relative_to(ROOT).as_posix()],
            cwd=ROOT, text=True)
        assert result.rstrip().endswith(": eol: lf")
FROZEN_V9_EXPECTED = {
    "image/kitten_on_walkway.jpg": (6546421, "b643c93a77fa68ab6f02ecd992e3c1044b9a442cbb5525096034b418285fb872"),
    "lorem/lorem-ipsum.txt": (12221, "7b912f8984776fdca3e5558f070180479675993e20977dbcb5e7ca5c5c622986"),
    "test.txt": (7, "7d89c4f517e3bd4b5e8e76687937005b602ea00c5cba3e25ef1fc6575a55103e"),
}
FROZEN_V9_AES_KEY = "aes:aWlpaWlpaWlpaWlpaWlpaWlpaWlpaWlpaWlpaWlpaWk="
UE58_V12_EXPECTED = {
    "DT_ParserWeapon.uasset": (1066, "d3fae6faed554ca98d2d02c517669272ef39df770ab13e7baacd8a093f880c36"),
    "DT_ParserWeapon.uexp": (230, "57b6a2e0e2688ac4ee18c000b745a06c844f699959dac7e427951793ae2d1f4c"),
    "L_ParserFixtures.uexp": (802, "b84ae10baaa66fcd438a4d2e29cbb986779c1f640b3ce686cb5ce47a7dfd59c5"),
    "L_ParserFixtures.umap": (2343, "20bb4f6677e60f920004a12e7b231d9c9dbdd399da9eeb22f47e9b475c89a0d1"),
    "T_ParserBulk.uasset": (1487, "4f518bc6fbcd20308a8a8927296f461fa03cb37cb35ec14220078be74f74f847"),
    "T_ParserBulk.ubulk": (5570560, "750386e56a90b3d3073fabb34ba525054b6beda7c6ef1376abac3b4cc200e96c"),
    "T_ParserBulk.uexp": (22308, "f3408c6168a9f6ff0934eda13026d7d9ed65345a7661afda43d82e2eae7c95bd"),
    "TestBlueprint.uasset": (3565, "70806823d99cd8c07ff972794042f513dd6cb7b99b951faba3081897424770d6"),
    "TestBlueprint.uexp": (1894, "dda43e54fb72c0d7bc525ce4cb235782a2030d02649fa002fd67163b113bee76"),
    "testCurveBase.uasset": (873, "642599686e276862f409cf14d42b3ae8e17ad849d5c1380d733f85fb52e0d189"),
    "testCurveBase.uexp": (193, "61cf6e21b708564750f5fb63d32cf516b5666e8d50d6e7efd5130905ba7595d4"),
    "testCurveBase1.uasset": (876, "f155ae84bf0726a8409dae8be162d4f64a7c974ae94c4cf6cbe98692be77148b"),
    "testCurveBase1.uexp": (220, "c777eff0dbd4a9e6cdced855ea677909d1e2d04d43b25035bf0488a63ef2a938"),
    "TestDataRow.uasset": (981, "35ab689138b67e42a2358ba3a65db0debf315f5a370c55348b3c5f3174aae82c"),
    "TestDataRow.uexp": (359, "2cfd726ca5ae49d0e4b047ac46d46c476b1ca197d1680df271296363dc18e50e"),
    "TestDataTable.uasset": (1046, "18f243bef71eab64976fc51de2bcabab35e7c70cad5d5b7334d1322439815a86"),
    "TestDataTable.uexp": (206, "ac0621233b8417ea692e177634fee91c102b4479b263ce985280e898cdae7d6d"),
    "TestMaterial.uasset": (2803, "0d949b49fedd9f2dc78f66bac03145c0b50ddddee8400394406a02b2b59cdebd"),
    "TestMaterial.uexp": (124909, "0a8b81380608c5fe354c650f020e69069d822377c5029921c5b06929342dca88"),
    "testrCurveTable.uasset": (1097, "5f7530c92ba6a9d8113590e85a371c3941aaed9b48311fa3f9e45910f1752e9e"),
    "testrCurveTable.uexp": (953, "9dad45cb801885dd6127f6e3228173f4b4e86623dbdcc1b569d9059cce671a34"),
    "TestRichCurveTable.uasset": (1068, "0372519b23c38846ac58e292e5f7fb32f3b2b86560f730dfc73895756e283f02"),
    "TestRichCurveTable.uexp": (578, "283bf6eb70dae81d46cdfe1c61508489937f994c360c8d65af2de7a7dcca4b7c"),
    "TestSimpleCurveTable.uasset": (1124, "5f6058d3d23beea86b2675ce35903d88ac91072cc2924614646b85771b702b94"),
    "TestSimpleCurveTable.uexp": (616, "b3060ab84a5b014bc44666ff209d3662e444b4ccf3749e66c96fdf34ec9cdde2"),
}


def _expected_tree():
    return {
        path: (source.stat().st_size, hashlib.sha256(source.read_bytes()).hexdigest())
        for path, source in EXPECTED.items()
    }


def _assert_pak(peare_lib, path):
    password = None
    if path.name == "v11-encrypted-index-and-data.pak":
        password = AES_KEY_HEX
    elif path.name == "v11-encrypted-compressed.pak":
        password = AES_KEY_BASE64
    expected = _expected_tree()
    if password is not None:
        expected = {
            "directory/nested.txt": (596, "246c88de650fb20d63abaeb7c1bd8556d0ea260bf4579beafe0b2597e00270a5"),
            "test.png": (10257, "d7d3e1c21a5b98621add61a4244a413abf5ad6413b0d25ba09bfd5536c75e3b1"),
            "test.txt": (446, "56293a80e0394d252e995f2debccea8223e4b5b2b150bee212729b3b39ac4d46"),
            "zeros.bin": (2048, "e5a00aa9991ac8a5ee3109844d84a55583bd20572ad3ffcd42792f3c36b183ad"),
        }
    with peare_lib.open_file(str(path), password) as opener:
        assert opener.container_format() == "UNREAL_PAK"
        tree = opener.normalized_tree(recurse_containers=False)
        actual = {row["path"]: (row["size"], row["sha256"]) for row in tree}
        assert actual == expected


def test_unreal_pak_v10_v11_payloads_match_independent_sources(peare_lib):
    assert all(path.is_file() for path in EXPECTED.values())
    for sample in SAMPLES:
        path = FIXTURES / sample
        assert path.is_file(), sample
        _assert_pak(peare_lib, path)


def test_unreal_pak_legacy_and_modern_multiblock_payloads(peare_lib):
    source = ROOT / "tests" / "formats" / "wad" / "fixtures" / "e1m4.wad"
    expected = (source.stat().st_size, hashlib.sha256(source.read_bytes()).hexdigest())
    for sample in (
        "v3-multiblock-gzip.pak",
        "v3-multiblock-zlib.pak",
        "v11-multiblock-zlib.pak",
    ):
        with peare_lib.open_file(str(FIXTURES / sample)) as opener:
            tree = opener.normalized_tree(recurse_containers=False)
            assert len(tree) == 1
            assert tree[0]["path"] == "e1m4.wad"
            assert (tree[0]["size"], tree[0]["sha256"]) == expected


def test_unreal_pak_is_detected_by_content(peare_lib, tmp_path):
    sample = tmp_path / "archive.bin"
    shutil.copyfile(FIXTURES / "v11-zlib.pak", sample)
    _assert_pak(peare_lib, sample)


def test_unreal_pak_encrypted_content_requires_valid_aes_key(peare_lib):
    sample = ENCRYPTED_FIXTURES / "v11-encrypted-index-and-data.pak"
    assert peare_lib.open_file(str(sample)) is None
    assert peare_lib.open_file(str(sample), "aes:" + "00" * 32) is None


def test_unreal_pak_frozen_v9_store_and_encrypted_compressed(peare_lib):
    for sample, password in (
        ("v9-frozen-unrealpak.pak", None),
        ("v9-frozen-compressed-encrypted-unrealpak.pak", FROZEN_V9_AES_KEY),
    ):
        fixture_path = ENCRYPTED_FIXTURES if password else FIXTURES
        with peare_lib.open_file(str(fixture_path / sample), password) as opener:
            assert opener.container_format() == "UNREAL_PAK"
            actual = {
                row["path"]: (row["size"], row["sha256"])
                for row in opener.normalized_tree(recurse_containers=False)
            }
            assert actual == FROZEN_V9_EXPECTED


def test_unreal_pak_frozen_v9_encrypted_rejects_wrong_key(peare_lib):
    sample = ENCRYPTED_FIXTURES / "v9-frozen-compressed-encrypted-unrealpak.pak"
    assert peare_lib.open_file(str(sample), "aes:" + "00" * 32) is None


def test_unreal_pak_ue58_v12_utf8_filenames(peare_lib):
    sample = FIXTURES / "ue5.8.2-v12-utf8-directory.pak"
    assert hashlib.sha256(sample.read_bytes()).hexdigest() == (
        "44a1a134aa515734f3d7cb6f7468e654c238d5c3036e1c24720a8abae1927518"
    )
    with peare_lib.open_file(str(sample)) as opener:
        assert opener.container_format() == "UNREAL_PAK"
        actual = {
            row["path"]: (row["size"], row["sha256"])
            for row in opener.normalized_tree(recurse_containers=False)
        }
        assert actual == UE58_V12_EXPECTED


def test_unreal_pak_opens_when_nested_in_zip(peare_lib, tmp_path):
    pak = FIXTURES / "ue5.8.2-v12-utf8-directory.pak"
    wrapper = tmp_path / "pak-inside.zip"
    with zipfile.ZipFile(wrapper, "w", compression=zipfile.ZIP_STORED) as archive:
        archive.write(pak, "nested/game.pak")
    with peare_lib.open_file(str(wrapper)) as opener:
        rows = opener.normalized_tree(max_depth=3)
        files = {row["path"]: (row["size"], row["sha256"]) for row in rows if row["sha256"]}
        rows_by_path = {row["path"]: row for row in rows}
        assert len(files) == len(UE58_V12_EXPECTED)
        for name in ("TestSimpleCurveTable.uexp", "testrCurveTable.uexp"):
            entry = rows_by_path[f"nested/game.pak/{name}"]
            assert not entry["is_container"]
        assert files["nested/game.pak/DT_ParserWeapon.uasset"] == UE58_V12_EXPECTED[
            "DT_ParserWeapon.uasset"
        ]
