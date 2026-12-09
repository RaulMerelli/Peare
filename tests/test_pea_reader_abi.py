import hashlib
from pathlib import Path

FORMATS = Path(__file__).resolve().parent / "formats"
PEA_FIXTURES = FORMATS / "pea" / "fixtures"


def test_pea_all_compression_methods_preserve_payloads(peare_lib):
    expected = {
        "pea-fixture/formats.md": (
            23399, "f344840f18ec45204701edf3c97141b4151e43f5c82d6bb37e2a9b3c1f5033b1"
        ),
        "pea-fixture/payload.txt": (
            1155, "a4adce0451504433597c9a3ea3e0259f4ff0f978f084ce7fa17f89527f88e294"
        ),
    }
    for method in range(4):
        opener = peare_lib.open_file(str(PEA_FIXTURES / f"pea-pc{method}.pea"))
        assert opener is not None, f"PEA PCOMPRESS{method} failed to open"
        try:
            assert opener.container_format() == "PEA"
            rows = {row["path"]: row for row in opener.normalized_tree()}
            method_expected = expected if method < 3 else {
                "pea-fixture/payload.txt": expected["pea-fixture/payload.txt"]
            }
            assert set(rows) == set(method_expected)
            for name, (size, digest) in method_expected.items():
                assert rows[name]["size"] == size
                assert rows[name]["sha256"] == digest
                payload = opener.read_member_bytes(name.rsplit("/", 1)[-1])
                assert len(payload) == size
                assert hashlib.sha256(payload).hexdigest() == digest
        finally:
            opener.close()


def test_pea_detection_uses_content_not_extension(peare_lib, tmp_path):
    source = PEA_FIXTURES / "pea-pc2.pea"
    renamed = tmp_path / "archive-without-format-suffix"
    renamed.write_bytes(source.read_bytes())
    opener = peare_lib.open_file(str(renamed))
    assert opener is not None, "content-based PEA detection rejected the archive"
    try:
        assert opener.container_format() == "PEA"
        assert len(opener.normalized_tree()) == 2
    finally:
        opener.close()


def test_pea_split_archive_opens_from_first_volume(peare_lib):
    first_volume = PEA_FIXTURES / "pea-split.000001.pea"
    opener = peare_lib.open_file(str(first_volume))
    assert opener is not None, "PEA split archive failed to open from volume 000001"
    try:
        rows = {row["path"]: row for row in opener.normalized_tree()}
        assert rows["pea-fixture/payload.txt"]["sha256"] == (
            "a4adce0451504433597c9a3ea3e0259f4ff0f978f084ce7fa17f89527f88e294"
        )
        assert rows["pea-fixture/formats.md"]["sha256"] == (
            "f344840f18ec45204701edf3c97141b4151e43f5c82d6bb37e2a9b3c1f5033b1"
        )
    finally:
        opener.close()


def test_pea_additional_digest_algorithms(peare_lib):
    expected_sha256 = "a4adce0451504433597c9a3ea3e0259f4ff0f978f084ce7fa17f89527f88e294"
    for fixture in (
        "pea-ripemd160.pea", "pea-whirlpool.pea", "pea-blake2s.pea", "pea-blake2b.pea"
    ):
        opener = peare_lib.open_file(str(PEA_FIXTURES / fixture))
        assert opener is not None, f"PEA digest fixture {fixture} failed to open"
        try:
            rows = opener.normalized_tree()
            assert len(rows) == 1
            assert rows[0]["path"].endswith("docs/formats/LZ4_STREAM.md")
            assert rows[0]["size"] == 1155
            assert rows[0]["sha256"] == expected_sha256
            payload = opener.read_member_bytes(rows[0]["path"].rsplit("/", 1)[-1])
            assert hashlib.sha256(payload).hexdigest() == expected_sha256
        finally:
            opener.close()


def test_pea_authenticated_encryption(peare_lib, tmp_path):
    expected_hash = "a4adce0451504433597c9a3ea3e0259f4ff0f978f084ce7fa17f89527f88e294"
    password = "pea-test-password"
    cascade_fixtures = (
        "pea-triats.pea", "pea-tritsa.pea", "pea-trisat.pea",
        "pea-sriats.pea", "pea-sritsa.pea", "pea-srisat.pea",
        "pea-hriats.pea", "pea-hritsa.pea", "pea-hrisat.pea",
        "pea-triple-pcompress2.pea",
    )
    for fixture in (
        "pea-aes128-eax.pea", "pea-aes128-hmac.pea", "pea-aes256-eax.pea",
        "pea-twofish128-eax.pea", "pea-twofish256-eax.pea",
        "pea-serpent128-eax.pea", "pea-serpent256-eax.pea", *cascade_fixtures
    ):
        source = PEA_FIXTURES / fixture
        assert peare_lib.open_file(str(source)) is None
        assert "password" in peare_lib.status_message(peare_lib.last_open_status).casefold()
        opener = peare_lib.open_file(str(source), password)
        assert opener is not None, (
            f"encrypted PEA fixture {fixture} failed to open: "
            f"{peare_lib.status_message(peare_lib.last_open_status)}"
        )
        try:
            rows = opener.normalized_tree()
            assert len(rows) == 1
            assert rows[0]["path"].endswith("payload.txt")
            assert rows[0]["size"] == 1155
            assert rows[0]["sha256"] == expected_hash
            payload = opener.read_member_bytes("payload.txt")
            assert hashlib.sha256(payload).hexdigest() == expected_hash
        finally:
            opener.close()

    negative_fixtures = (
        "pea-aes128-eax.pea", "pea-triats.pea", "pea-sriats.pea", "pea-hriats.pea"
    )
    for fixture in negative_fixtures:
        source = PEA_FIXTURES / fixture
        assert peare_lib.open_file(str(source), "wrong-password") is None
        assert "password" in peare_lib.status_message(peare_lib.last_open_status).casefold()
        for mutation in ("ciphertext", "tag"):
            damaged = bytearray(source.read_bytes())
            algorithm = damaged[18]
            encrypted_header_size = 68 if 0x44 <= algorithm <= 0x4C else 36
            offset = (encrypted_header_size + (4 if damaged[16] else 0)
                      if mutation == "ciphertext" else len(damaged) - 1)
            damaged[offset] ^= 0x01
            damaged_path = tmp_path / f"{fixture}.{mutation}"
            damaged_path.write_bytes(damaged)
            assert peare_lib.open_file(str(damaged_path), password) is None
            assert "password" in peare_lib.status_message(peare_lib.last_open_status).casefold()
