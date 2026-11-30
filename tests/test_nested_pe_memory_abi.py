from pathlib import Path

from test_callback_source_abi import CallbackSource


def test_callback_pe_opens_without_materializing_a_temp_file(peare_lib, tmp_path, monkeypatch):
    source_path = Path(__file__).resolve().parent / "formats/pe/fixtures/MerelliBattleShip.exe"
    assert source_path.is_file()
    monkeypatch.setenv("TEMP", str(tmp_path))
    monkeypatch.setenv("TMP", str(tmp_path))

    source = CallbackSource(peare_lib, source_path)
    opener = None
    try:
        opener = peare_lib._open_source(source.handle)
        assert opener is not None
        assert opener.container_format() == "PE"
        assert list(tmp_path.iterdir()) == []
    finally:
        if opener is not None:
            opener.close()
        peare_lib._lib.peare_source_destroy(source.handle)
