"""Check GNU Binutils Motorola S-Record samples through the public Opener ABI."""

import ctypes as C
from pathlib import Path

import peare_opener as po
import pytest


ROOT = Path(__file__).resolve().parents[1]
FIXTURES = ROOT / "tests" / "formats" / "srec" / "fixtures"
SOURCE = ROOT / "docs" / "formats" / "LZ4_STREAM.md"
SOURCE_BYTES = SOURCE.read_bytes()


@pytest.mark.parametrize(
    ("name", "address", "start_type"),
    [
        ("LZ4-low.srec", 0, "S9"),
        ("LZ4-mid.srec", 0x10000, "S8"),
        ("LZ4-high.srec", 0x1000000, "S7"),
    ],
)
def test_srec_address_widths_through_public_abi(peare_lib, name, address, start_type):
    opener = peare_lib.open_file(str(FIXTURES / name))
    assert opener is not None
    with opener:
        assert opener.container_format() == "MOTOROLA_SREC"
        data_records = []
        headers = []
        starts = []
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
                        kind = context.type_utf8.to_bytes()
                        name_bytes = context.identifier_utf8.to_bytes()
                        if kind == b"SREC_DATA":
                            blob = po._Blob()
                            assert peare_lib._lib.peare_resource_get_payload(
                                resource, C.byref(blob)
                            ) == 0
                            try:
                                data_records.append((context.data_offset, blob.to_bytes()))
                            finally:
                                peare_lib._lib.peare_blob_free(C.byref(blob))
                        elif kind == b"SREC_HEADER":
                            blob = po._Blob()
                            assert peare_lib._lib.peare_resource_get_payload(
                                resource, C.byref(blob)
                            ) == 0
                            try:
                                headers.append(blob.to_bytes())
                            finally:
                                peare_lib._lib.peare_blob_free(C.byref(blob))
                        elif kind == b"SREC_START_ADDRESS":
                            starts.append(name_bytes)
                    finally:
                        peare_lib._lib.peare_resource_context_free(C.byref(context))
                finally:
                    peare_lib._lib.peare_resource_destroy(resource)

        assert data_records == [(address, SOURCE_BYTES)]
        assert len(headers) == 1
        assert name.rsplit(".", 1)[0].encode() in headers[0]
        assert starts == [f"{start_type} entry point 0x{address:08x}".encode()]


def test_srec_detection_uses_content_not_extension(peare_lib, tmp_path):
    renamed = tmp_path / "firmware.txt"
    renamed.write_bytes((FIXTURES / "LZ4-low.srec").read_bytes())
    opener = peare_lib.open_file(str(renamed))
    assert opener is not None
    with opener:
        assert opener.container_format() == "MOTOROLA_SREC"


@pytest.mark.parametrize(
    ("name", "count", "expected_data"),
    [
        ("LZ4-s5.srec", 1155, SOURCE_BYTES),
        ("constant-s6.srec", 65536, b"\xA5" * 65536),
    ],
)
def test_srec_data_count_records_through_public_abi(
    peare_lib, name, count, expected_data
):
    opener = peare_lib.open_file(str(FIXTURES / name))
    assert opener is not None
    with opener:
        observed_counts = []
        data_payloads = []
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
                        kind = context.type_utf8.to_bytes()
                        if kind in (b"SREC_RECORD_COUNT", b"SREC_DATA"):
                            blob = po._Blob()
                            assert peare_lib._lib.peare_resource_get_payload(
                                resource, C.byref(blob)
                            ) == 0
                            try:
                                payload = blob.to_bytes()
                            finally:
                                peare_lib._lib.peare_blob_free(C.byref(blob))
                            if kind == b"SREC_RECORD_COUNT":
                                observed_counts.append(int.from_bytes(payload, "big"))
                            else:
                                data_payloads.append(payload)
                    finally:
                        peare_lib._lib.peare_resource_context_free(C.byref(context))
                finally:
                    peare_lib._lib.peare_resource_destroy(resource)

        assert observed_counts == [count]
        assert b"".join(data_payloads) == expected_data


def test_srec_sparse_segments_preserve_addresses_through_public_abi(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "LZ4-sparse.srec"))
    assert opener is not None
    with opener:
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
                        if context.type_utf8.to_bytes() == b"SREC_DATA":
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

        assert segments == [(0x1000, SOURCE_BYTES), (0x2000, SOURCE_BYTES)]
