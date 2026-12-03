"""Check GNU Binutils Tektronix Extended HEX fixtures through the public ABI."""

import ctypes as C
import hashlib
from pathlib import Path

import peare_opener as po


ROOT = Path(__file__).resolve().parents[1]
FIXTURES = ROOT / "tests" / "formats" / "tekhex" / "fixtures"
SOURCE = ROOT / "docs" / "formats" / "LZ4_STREAM.md"
SOURCE_BYTES = SOURCE.read_bytes()
SPARSE_BYTES = 2062
SPARSE_HASH = bytes.fromhex(
    "84f1b1405488f766cfeae58d72cd7d73aef6d38654bb16887f13ef337fd659a0"
)


def read_resources(peare_lib, opener):
    resources = []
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
                    payload = None
                    blob = po._Blob()
                    if peare_lib._lib.peare_resource_get_payload(
                        resource, C.byref(blob)
                    ) == 0:
                        try:
                            payload = blob.to_bytes()
                        finally:
                            peare_lib._lib.peare_blob_free(C.byref(blob))
                    resources.append(
                        (
                            context.type_utf8.to_bytes(),
                            context.identifier_utf8.to_bytes(),
                            context.data_offset,
                            context.data_size,
                            payload,
                        )
                    )
                finally:
                    peare_lib._lib.peare_resource_context_free(C.byref(context))
            finally:
                peare_lib._lib.peare_resource_destroy(resource)
    return resources


def test_tekhex_low_and_64_bit_addresses_through_public_abi(peare_lib):
    for name, address, start in [
        ("README-low.tek", 0, 0),
        ("README-high.tek", 0x100000000, 0),
    ]:
        opener = peare_lib.open_file(str(FIXTURES / name))
        assert opener is not None
        with opener:
            assert opener.container_format() == "TEKTRONIX_HEX"
            resources = read_resources(peare_lib, opener)
            names = [item[1] for item in resources]
            assert len(names) == len(set(names))
            data = [item for item in resources if item[0] == b"TEKHEX_DATA"]
            starts = [item for item in resources if item[0] == b"TEKHEX_START_ADDRESS"]
            blocks = [item for item in resources if item[0] == b"TEKHEX_SYMBOL_BLOCK"]
            symbols = [item for item in resources if item[0] == b"TEKHEX_SYMBOL"]
            sections = [item for item in resources if item[0] == b"TEKHEX_SECTION_RANGE"]
            assert [(item[2], item[4]) for item in data] == [(address, SOURCE_BYTES)]
            assert [item[2] for item in starts] == [start]
            assert blocks
            assert symbols
            assert sections


def test_tekhex_sparse_segments_through_public_abi(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "README-sparse.tek"))
    assert opener is not None
    with opener:
        assert opener.container_format() == "TEKTRONIX_HEX"
        resources = read_resources(peare_lib, opener)
        names = [item[1] for item in resources]
        assert len(names) == len(set(names))
        data = [item for item in resources if item[0] == b"TEKHEX_DATA"]
        symbol_blocks = [item for item in resources if item[0] == b"TEKHEX_SYMBOL_BLOCK"]
        sections = [item for item in resources if item[0] == b"TEKHEX_SECTION_RANGE"]
        assert [(item[2], item[3]) for item in data] == [(0, SPARSE_BYTES), (0x100000, SPARSE_BYTES)]
        assert all(len(item[4]) == SPARSE_BYTES for item in data)
        assert all(hashlib.sha256(item[4]).digest() == SPARSE_HASH for item in data)
        assert symbol_blocks
        assert sections


def test_tekhex_detection_uses_content_not_extension(peare_lib, tmp_path):
    renamed = tmp_path / "firmware.txt"
    renamed.write_bytes((FIXTURES / "README-low.tek").read_bytes())
    opener = peare_lib.open_file(str(renamed))
    assert opener is not None
    with opener:
        assert opener.container_format() == "TEKTRONIX_HEX"
