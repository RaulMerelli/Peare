"""Check XBE embedded XPR0 resources through the public Opener ABI."""

import hashlib
from pathlib import Path

from conftest import ROOT
from peare_opener import _Context, _HANDLE


FIXTURE = ROOT / "tests" / "fixtures" / "xbe" / "xbe-with-xpr.xbe"
FIXTURE_SHA256 = "fb5cf1b135b4e4c24cd30b545415ca09f3f085017f0b035808b852bd613aaf22"
RESOURCE_PAYLOAD_SHA256 = "2f8b4de3fe3a1f6d4956bbd84278dce754dd44d8cb72ec5e315c7b685760cb92"
RESOURCE_DESCRIPTOR_SHA256 = "b21998a8643adae0f33c060353236d8cfa86f628e5f31ad6c01623ca8222eace"


def _read_named_resource(opener, expected_name):
    for folder in range(opener.folder_count()):
        for index in range(opener.resource_count(folder)):
            resource = _HANDLE()
            assert opener._L.peare_opener_open_resource_at(
                opener._h, folder, index, resource
            ) == 0
            try:
                context = _Context()
                assert opener._L.peare_resource_get_context(resource, context) == 0
                try:
                    name = context.identifier_utf8.to_bytes().decode("utf-8", "replace")
                    size = int(context.data_size)
                finally:
                    opener._L.peare_resource_context_free(context)
                if name != expected_name:
                    continue
                output = bytearray()
                offset = 0
                while offset < size:
                    chunk = opener._lib.read_resource(
                        resource, offset, min(64 * 1024, size - offset)
                    )
                    assert chunk
                    output.extend(chunk)
                    offset += len(chunk)
                return bytes(output)
            finally:
                opener._L.peare_resource_destroy(resource)
    raise AssertionError(f"XBE resource not found: {expected_name}")


def test_xbe_exposes_xpr0_descriptor_and_texture_payload(peare_lib):
    fixture = Path(FIXTURE)
    assert hashlib.sha256(fixture.read_bytes()).hexdigest() == FIXTURE_SHA256
    with peare_lib.open_file(str(fixture)) as opener:
        assert opener.container_format() == "XBE"
        paths = {item["path"] for item in opener.normalized_tree(recurse_containers=False)}
        assert "header_signature.bin" in paths
        assert "certificate.bin" in paths
        assert "image_header.txt" in paths
        assert ".text" in paths
        assert ".rdata" in paths
        stem = ".rdata_embedded_0_resource_0000"
        assert f".rdata/{stem}.txt" in paths
        assert f".rdata/{stem}.bin" in paths
        assert f".rdata/{stem}_payload.bin" in paths

        metadata = _read_named_resource(opener, f"{stem}.txt").decode("utf-8")
        assert "KIND: TEXTURE" in metadata
        assert "DATA OFFSET: 0X00000000" in metadata
        descriptor = _read_named_resource(opener, f"{stem}.bin")
        payload = _read_named_resource(opener, f"{stem}_payload.bin")
        assert len(descriptor) == 20
        assert hashlib.sha256(descriptor).hexdigest() == RESOURCE_DESCRIPTOR_SHA256
        assert len(payload) == 262144
        assert hashlib.sha256(payload).hexdigest() == RESOURCE_PAYLOAD_SHA256
