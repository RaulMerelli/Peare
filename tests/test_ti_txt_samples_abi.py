"""Check SRecord-generated TI-TXT samples through the public Opener ABI."""

import ctypes as C
from pathlib import Path

import peare_opener as po
import pytest


ROOT = Path(__file__).resolve().parents[1]
FIXTURES = ROOT / "tests" / "formats" / "ti_txt" / "fixtures"
SOURCE_BYTES = (ROOT / "docs" / "formats" / "LZ4_STREAM.md").read_bytes()


@pytest.mark.parametrize(
    ("name", "expected"),
    [
        ("README-low.txt", [(0x1000, SOURCE_BYTES)]),
        ("README-sparse.txt", [(0x1000, SOURCE_BYTES), (0x2000, SOURCE_BYTES)]),
        ("top-address.txt", [(0xFFFF, b"\xA5")]),
    ],
)
def test_ti_txt_segments_through_public_abi(peare_lib, name, expected):
    opener = peare_lib.open_file(str(FIXTURES / name))
    assert opener is not None
    with opener:
        assert opener.container_format() == "TI_TXT"
        segments = []
        for folder in range(opener.folder_count()):
            for index in range(opener.resource_count(folder)):
                resource = po._HANDLE()
                assert peare_lib._lib.peare_opener_open_resource_at(
                    opener._h, folder, index, C.byref(resource)
                ) == 0
                try:
                    context = po._Context()
                    assert peare_lib._lib.peare_resource_get_context(
                        resource, C.byref(context)
                    ) == 0
                    try:
                        if context.type_utf8.to_bytes() == b"TI_TXT_DATA":
                            blob = po._Blob()
                            assert peare_lib._lib.peare_resource_get_payload(
                                resource, C.byref(blob)
                            ) == 0
                            try:
                                segments.append((context.data_offset, blob.to_bytes()))
                            finally:
                                peare_lib._lib.peare_blob_free(C.byref(blob))
                    finally:
                        peare_lib._lib.peare_resource_context_free(C.byref(context))
                finally:
                    peare_lib._lib.peare_resource_destroy(resource)

        assert segments == expected


def test_ti_txt_detection_uses_content_not_extension(peare_lib, tmp_path):
    renamed = tmp_path / "firmware.dat"
    renamed.write_bytes((FIXTURES / "README-low.txt").read_bytes())
    opener = peare_lib.open_file(str(renamed))
    assert opener is not None
    with opener:
        assert opener.container_format() == "TI_TXT"
