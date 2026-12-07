"""Exercise native ZPAQ journal reading through the public Opener ABI."""

import hashlib
from pathlib import Path

import peare_opener as po
import pytest


REPO = Path(__file__).resolve().parents[1]
FIXTURES = REPO / "tests" / "formats" / "zpaq" / "fixtures"


@pytest.mark.parametrize("method", range(6))
def test_zpaq_standard_method_archives_match_source_files(peare_lib, method):
    archive = FIXTURES / f"standard-method-{method}.zpaq"
    opener = peare_lib.open_file(str(archive))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    with opener:
        expected = {
            "alpha.txt": (FIXTURES / "input-v1" / "alpha.txt").read_bytes(),
            "beta.txt": (FIXTURES / "input-v2" / "beta.txt").read_bytes(),
        }
        tree = opener.normalized_tree()
        assert {row["path"] for row in tree} == set(expected)
        for row in tree:
            payload = expected[row["path"]]
            assert row["size"] == len(payload)
            assert row["sha256"] == hashlib.sha256(payload).hexdigest()
            assert opener.read_member_bytes(row["path"]) == payload


def test_zpaq_two_update_journal_matches_all_source_versions(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "journal-two-updates.zpaq"))
    assert opener is not None
    with opener:
        assert opener.container_format() == "ZPAQ"
        tree = opener.normalized_tree()
        by_path = {row["path"]: row for row in tree}

        old_alpha = (FIXTURES / "input-v1" / "alpha.txt").read_bytes()
        new_alpha = (FIXTURES / "input-v2" / "alpha.txt").read_bytes()
        beta = (FIXTURES / "input-v2" / "beta.txt").read_bytes()
        old_versions = [row for path, row in by_path.items()
                        if path.startswith("alpha.txt [version ")]

        assert len(tree) == 3
        assert by_path["alpha.txt"]["sha256"] == hashlib.sha256(new_alpha).hexdigest()
        assert len(old_versions) == 1
        assert old_versions[0]["sha256"] == hashlib.sha256(old_alpha).hexdigest()
        assert by_path["beta.txt"]["sha256"] == hashlib.sha256(beta).hexdigest()


def test_zpaq_647_fragile_journal_uses_hash_table_fragment_sizes(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "journal-fragile-6.47.zpaq"))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    with opener:
        tree = opener.normalized_tree()
        expected = {
            "alpha.txt": (FIXTURES / "input-v1" / "alpha.txt").read_bytes(),
            "beta.txt": (FIXTURES / "input-v2" / "beta.txt").read_bytes(),
            "input.bin": (FIXTURES / "input-endian-ambiguous-v1.bin").read_bytes(),
        }
        assert {row["path"] for row in tree} == set(expected)
        for row in tree:
            payload = expected[row["path"]]
            assert row["size"] == len(payload)
            assert row["sha256"] == hashlib.sha256(payload).hexdigest()
            assert opener.read_member_bytes(row["path"]) == payload


def test_zpaq_incomplete_update_preserves_previous_committed_state(peare_lib):
    baseline = peare_lib.open_file(str(FIXTURES / "journal-two-updates.zpaq"))
    interrupted = peare_lib.open_file(str(FIXTURES / "journal-interrupted-update.zpaq"))
    assert baseline is not None
    assert interrupted is not None
    with baseline, interrupted:
        expected = baseline.normalized_tree()
        actual = interrupted.normalized_tree()
        assert actual == expected
        for row in expected:
            assert interrupted.read_member_bytes(row["path"]) == baseline.read_member_bytes(row["path"])


def test_zpaq_interrupted_update_prefixes_preserve_committed_state(peare_lib, tmp_path):
    baseline_path = FIXTURES / "journal-two-updates.zpaq"
    baseline = peare_lib.open_file(str(baseline_path))
    source = (FIXTURES / "journal-interrupted-update.zpaq").read_bytes()
    block_markers = [
        offset for offset in range(len(source)) if source.startswith(b"zPQ", offset)
    ]
    assert len(block_markers) >= 2
    c_block_start = block_markers[-2] - 13
    d_block_start = block_markers[-1] - 13
    assert c_block_start == baseline_path.stat().st_size
    cuts = set(range(c_block_start, block_markers[-2] + 3))
    cuts.update((d_block_start, d_block_start + 1024, len(source) // 4,
                 len(source) // 2, len(source) * 3 // 4))
    assert baseline is not None
    with baseline:
        expected = baseline.normalized_tree()
        for cut in sorted(cuts):
            path = tmp_path / f"interrupted-prefix-{cut}.zpaq"
            path.write_bytes(source[:cut])
            interrupted = peare_lib.open_file(str(path))
            assert interrupted is not None, (
                f"cut={cut}: {peare_lib.status_message(peare_lib.last_open_status)}"
            )
            with interrupted:
                assert interrupted.normalized_tree() == expected
                for row in expected:
                    assert interrupted.read_member_bytes(row["path"]) == baseline.read_member_bytes(row["path"])


def test_zpaq_journal_accepts_multiple_index_blocks_in_one_transaction(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "journal-multiple-index-blocks.zpaq"))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    with opener:
        tree = opener.normalized_tree()
        files = {row["path"]: row for row in tree if row["path"] != "source/"}
        expected = {f"source/f{i:04}.txt" for i in range(700)}

        assert {row["path"] for row in tree} == expected | {"source/"}
        assert set(files) == expected
        for i in range(700):
            path = f"source/f{i:04}.txt"
            expected_payload = f"payload-{i:04}".encode("ascii")
            assert files[path]["size"] == len(expected_payload)
            assert opener.read_member_bytes(path) == expected_payload


def test_zpaq_journal_reuses_deduplicated_fragment(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "journal-deduplicated-files.zpaq"))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    with opener:
        tree = opener.normalized_tree()
        expected = (FIXTURES / "input-v1" / "alpha.txt").read_bytes()
        expected_hash = hashlib.sha256(expected).hexdigest()
        by_path = {row["path"]: row for row in tree}

        assert set(by_path) == {"alpha.txt", "duplicate.txt"}
        for path in ("alpha.txt", "duplicate.txt"):
            assert by_path[path]["size"] == len(expected)
            assert by_path[path]["sha256"] == expected_hash
            assert opener.read_member_bytes(path) == expected


def test_zpaq_journal_fragment_sha1_mismatch_is_rejected(peare_lib, tmp_path):
    source = (FIXTURES / "journal-deduplicated-files.zpaq").read_bytes()
    expected = (FIXTURES / "input-v1" / "alpha.txt").read_bytes()
    digest = hashlib.sha1(expected).digest()
    offset = source.find(digest)
    assert offset >= 0 and source.find(digest, offset + 1) < 0
    damaged = bytearray(source)
    damaged[offset] ^= 1
    path = tmp_path / "bad-fragment-hash.zpaq"
    path.write_bytes(damaged)

    assert peare_lib.open_file(str(path)) is None


def test_zpaq_journal_deletion_removes_latest_file_and_keeps_history(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "journal-deleted-file.zpaq"))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    with opener:
        tree = opener.normalized_tree()
        by_path = {row["path"]: row for row in tree}
        alpha = (FIXTURES / "input-v1" / "alpha.txt").read_bytes()
        beta = (FIXTURES / "input-v2" / "beta.txt").read_bytes()
        historical_beta = [path for path in by_path
                           if path.startswith("source/beta.txt [version ")]

        assert "source/alpha.txt" in by_path
        assert "source/beta.txt" not in by_path
        assert len(historical_beta) == 1
        assert opener.read_member_bytes("source/alpha.txt") == alpha
        assert opener.read_member_bytes(historical_beta[0]) == beta


def test_zpaq_journal_readd_preserves_each_file_version(peare_lib):
    opener = peare_lib.open_file(
        str(FIXTURES / "journal-four-updates-readd.zpaq")
    )
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    with opener:
        expected_alpha_v1 = (FIXTURES / "input-v1" / "alpha.txt").read_bytes()
        expected_alpha_v2 = (FIXTURES / "input-v2" / "alpha.txt").read_bytes()
        expected_beta = (FIXTURES / "input-v2" / "beta.txt").read_bytes()
        files = [row for row in opener.normalized_tree()
                 if not row["path"].endswith("/") and
                 not row["path"].startswith("source/ [version ")]
        by_path = {row["path"]: row for row in files}
        alpha_versions = [row for path, row in by_path.items()
                          if path.startswith("source/alpha.txt [version ")]
        beta_versions = [row for path, row in by_path.items()
                         if path.startswith("source/beta.txt [version ")]

        assert len(files) == 5
        assert len(alpha_versions) == 2
        assert {row["sha256"] for row in alpha_versions} == {
            hashlib.sha256(expected_alpha_v1).hexdigest(),
            hashlib.sha256(expected_alpha_v2).hexdigest(),
        }
        assert by_path["source/alpha.txt"]["sha256"] == hashlib.sha256(expected_beta).hexdigest()
        assert opener.read_member_bytes("source/alpha.txt") == expected_beta
        assert len(beta_versions) == 1
        assert beta_versions[0]["sha256"] == hashlib.sha256(expected_beta).hexdigest()
        assert by_path["source/beta.txt"]["sha256"] == hashlib.sha256(expected_beta).hexdigest()
        assert opener.read_member_bytes(beta_versions[0]["path"]) == expected_beta
        assert opener.read_member_bytes("source/beta.txt") == expected_beta


def test_zpaq_isse_entropy_stream_matches_official_output(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "model-isse-v1.zpaq"))
    assert opener is not None
    with opener:
        tree = opener.normalized_tree()
        assert len(tree) == 1
        row = tree[0]
        expected = (FIXTURES / "input-v1" / "alpha.txt").read_bytes()
        assert row["sha256"] == hashlib.sha256(expected).hexdigest()
        assert opener.read_member_bytes(row["path"]) == expected


def test_zpaq_isse_sizebits3_matches_official_output(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "isse-sizebits3-beta-v1.zpaq"))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    with opener:
        tree = opener.normalized_tree()
        expected = (FIXTURES / "input-v2" / "beta.txt").read_bytes()
        assert len(tree) == 1
        assert tree[0]["size"] == len(expected)
        assert tree[0]["sha256"] == hashlib.sha256(expected).hexdigest()
        assert opener.read_member_bytes(tree[0]["path"]) == expected


def test_zpaq_isse_context_collision_preserves_h0_priority_tie(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "isse-context-tie-v1.zpaq"))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    with opener:
        tree = opener.normalized_tree()
        expected = (FIXTURES / "input-v1" / "alpha.txt").read_bytes()
        assert [row["path"] for row in tree] == ["alpha.txt"]
        assert tree[0]["size"] == len(expected)
        assert tree[0]["sha256"] == hashlib.sha256(expected).hexdigest()
        assert opener.read_member_bytes("alpha.txt") == expected


def test_zpaq_cm_entropy_stream_matches_official_output(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "cm-small-v1.zpaq"))
    assert opener is not None
    with opener:
        tree = opener.normalized_tree()
        expected = (FIXTURES / "input-v1" / "alpha.txt").read_bytes()
        assert [row["path"] for row in tree] == ["alpha.txt"]
        assert tree[0]["sha256"] == hashlib.sha256(expected).hexdigest()
        assert opener.read_member_bytes("alpha.txt") == expected


def test_zpaq_segment_sha1_mismatch_is_rejected(peare_lib, tmp_path):
    source = (FIXTURES / "cm-small-v1.zpaq").read_bytes()
    markers = [i for i in range(len(source) - 21)
               if source[i] == 253 and source[i + 21] == 255]
    assert len(markers) == 1
    damaged = bytearray(source)
    damaged[markers[0] + 1] ^= 1
    path = tmp_path / "bad-segment-hash.zpaq"
    path.write_bytes(damaged)

    assert peare_lib.open_file(str(path)) is None


@pytest.mark.parametrize("fixture", [
    "model-match-small-v1.zpaq",
    "model-avg-small-v1.zpaq",
    "model-sse-small-v1.zpaq",
])
def test_zpaq_model_component_matches_official_output(peare_lib, fixture):
    opener = peare_lib.open_file(str(FIXTURES / fixture))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    with opener:
        tree = opener.normalized_tree()
        expected = (FIXTURES / "input-v1" / "alpha.txt").read_bytes()
        assert len(tree) == 1
        assert tree[0]["sha256"] == hashlib.sha256(expected).hexdigest()
        assert opener.read_member_bytes(tree[0]["path"]) == expected


def test_zpaq_sse_rejects_start_above_limit(peare_lib, tmp_path):
    source = (FIXTURES / "model-sse-small-v1.zpaq").read_bytes()
    block = source.find(b"zPQ")
    assert block >= 0
    header_size = int.from_bytes(source[block + 5:block + 7], "little")
    header_start = block + 7
    header_end = header_start + header_size
    component_count = source[header_start + 4]
    argument_counts = {1: 1, 2: 2, 3: 1, 4: 2, 5: 3, 6: 5, 7: 5, 8: 2, 9: 4}
    offset = header_start + 5
    damaged = bytearray(source)
    sse_found = False
    for _ in range(component_count):
        component = source[offset]
        count = argument_counts[component]
        args = offset + 1
        if component == 9:
            assert args + count <= header_end
            assert source[args + 2] <= source[args + 3] * 4
            damaged[args + 2] = 255
            damaged[args + 3] = 0
            sse_found = True
            break
        offset = args + count
    assert sse_found
    path = tmp_path / "sse-invalid-start-limit.zpaq"
    path.write_bytes(damaged)

    assert peare_lib.open_file(str(path)) is None


def test_zpaq_mix_rate8_matches_official_output(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "model-mix-rate0-v1.zpaq"))
    assert opener is not None
    with opener:
        tree = opener.normalized_tree()
        assert len(tree) == 1
        row = tree[0]
        expected = (FIXTURES / "input-v1" / "alpha.txt").read_bytes()
        assert row["path"].endswith("input-v1/alpha.txt")
        assert not row["path"].startswith("/")
        assert ":" not in row["path"]
        assert row["sha256"] == hashlib.sha256(expected).hexdigest()
        assert opener.read_member_bytes(row["path"]) == expected


def test_zpaq_adaptive_mix2_matches_official_output(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "adaptive-mix2-rate24-v1.zpaq"))
    assert opener is not None
    with opener:
        tree = opener.normalized_tree()
        expected = (FIXTURES / "input-v1" / "alpha.txt").read_bytes()
        assert [row["path"] for row in tree] == ["alpha.txt"]
        assert tree[0]["sha256"] == hashlib.sha256(expected).hexdigest()
        assert opener.read_member_bytes("alpha.txt") == expected


def test_zpaq_mix2_context_mask_selects_the_declared_cell(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "mix2-sizebits1-mask0-v1.zpaq"))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    with opener:
        tree = opener.normalized_tree()
        expected = (FIXTURES / "input-v1" / "alpha.txt").read_bytes()
        assert len(tree) == 1
        assert tree[0]["sha256"] == hashlib.sha256(expected).hexdigest()
        assert opener.read_member_bytes(tree[0]["path"]) == expected


def test_zpaq_mix_two_inputs_fixed_weights_matches_official_output(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "mix-two-inputs-rate0-v1.zpaq"))
    assert opener is not None
    with opener:
        tree = opener.normalized_tree()
        expected = (FIXTURES / "input-v1" / "alpha.txt").read_bytes()
        assert [row["path"] for row in tree] == ["alpha.txt"]
        assert tree[0]["sha256"] == hashlib.sha256(expected).hexdigest()
        assert opener.read_member_bytes("alpha.txt") == expected


def test_zpaq_adaptive_mix_one_input_matches_official_output(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "adaptive-mix-one-input-v1.zpaq"))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    with opener:
        tree = opener.normalized_tree()
        expected = (FIXTURES / "input-v1" / "alpha.txt").read_bytes()
        assert len(tree) == 1
        assert tree[0]["sha256"] == hashlib.sha256(expected).hexdigest()
        assert opener.read_member_bytes(tree[0]["path"]) == expected


def test_zpaq_adaptive_mix_negative_prediction_tie_matches_official_output(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "mix-one-input-negative-tie-v1.zpaq"))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    with opener:
        tree = opener.normalized_tree()
        expected = (FIXTURES / "input-v1" / "alpha.txt").read_bytes()
        assert [row["path"] for row in tree] == ["alpha.txt"]
        assert tree[0]["sha256"] == hashlib.sha256(expected).hexdigest()
        assert opener.read_member_bytes("alpha.txt") == expected


def test_zpaq_mix_negative_prediction_rate0_matches_official_output(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "mix-one-input-negative-rate0-v1.zpaq"))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    with opener:
        tree = opener.normalized_tree()
        expected = (FIXTURES / "input-v1" / "alpha.txt").read_bytes()
        assert [row["path"] for row in tree] == ["alpha.txt"]
        assert tree[0]["sha256"] == hashlib.sha256(expected).hexdigest()
        assert opener.read_member_bytes("alpha.txt") == expected


def test_zpaq_mix_one_input_rate0_matches_official_output(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "mix-one-input-rate0-v1.zpaq"))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    with opener:
        tree = opener.normalized_tree()
        expected = (FIXTURES / "input-v1" / "alpha.txt").read_bytes()
        assert len(tree) == 1
        assert tree[0]["sha256"] == hashlib.sha256(expected).hexdigest()
        assert opener.read_member_bytes(tree[0]["path"]) == expected


def test_zpaq_mix_one_input_p180_rate0_matches_official_output(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "mix-one-input-p180-rate0-v1.zpaq"))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    with opener:
        tree = opener.normalized_tree()
        expected = (FIXTURES / "input-v1" / "alpha.txt").read_bytes()
        assert [row["path"] for row in tree] == ["alpha.txt"]
        assert tree[0]["sha256"] == hashlib.sha256(expected).hexdigest()
        assert opener.read_member_bytes("alpha.txt") == expected


def test_zpaq_mix_adaptive_rate_with_zero_gradient_matches_official_output(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "mix-one-input-neutral-v1.zpaq"))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    with opener:
        tree = opener.normalized_tree()
        expected = (FIXTURES / "input-v1" / "alpha.txt").read_bytes()
        assert [row["path"] for row in tree] == ["alpha.txt"]
        assert tree[0]["sha256"] == hashlib.sha256(expected).hexdigest()
        assert opener.read_member_bytes("alpha.txt") == expected


def test_zpaq_adaptive_mix_one_input_balanced_matches_official_output(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "mix-one-input-balanced-v1.zpaq"))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    with opener:
        tree = opener.normalized_tree()
        expected = (FIXTURES / "input-v1" / "alpha.txt").read_bytes()
        assert len(tree) == 1
        assert tree[0]["sha256"] == hashlib.sha256(expected).hexdigest()
        assert opener.read_member_bytes(tree[0]["path"]) == expected


def test_zpaq_adaptive_mix_one_input_p160_matches_official_output(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "mix-one-input-p160-v1.zpaq"))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    with opener:
        tree = opener.normalized_tree()
        expected = (FIXTURES / "input-v1" / "alpha.txt").read_bytes()
        assert len(tree) == 1
        assert tree[0]["sha256"] == hashlib.sha256(expected).hexdigest()
        assert opener.read_member_bytes(tree[0]["path"]) == expected


def test_zpaq_adaptive_mix2_equal_prediction_matches_official_output(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "mix2-const-p208-v1.zpaq"))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    with opener:
        tree = opener.normalized_tree()
        expected = (FIXTURES / "input-v1" / "alpha.txt").read_bytes()
        assert [row["path"] for row in tree] == ["alpha.txt"]
        assert tree[0]["sha256"] == hashlib.sha256(expected).hexdigest()
        assert opener.read_member_bytes("alpha.txt") == expected


def test_zpaq_adaptive_mix2_matched_first_gradient_matches_official_output(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "mix2-const-p208-matched-rate-v1.zpaq"))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    with opener:
        tree = opener.normalized_tree()
        expected = (FIXTURES / "input-v1" / "alpha.txt").read_bytes()
        assert [row["path"] for row in tree] == ["alpha.txt"]
        assert tree[0]["sha256"] == hashlib.sha256(expected).hexdigest()
        assert opener.read_member_bytes("alpha.txt") == expected


def test_zpaq_adaptive_mix_one_input_p180_matches_official_output(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "mix-one-input-p180-v1.zpaq"))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    with opener:
        tree = opener.normalized_tree()
        expected = (FIXTURES / "input-v1" / "alpha.txt").read_bytes()
        assert len(tree) == 1
        assert tree[0]["sha256"] == hashlib.sha256(expected).hexdigest()
        assert opener.read_member_bytes(tree[0]["path"]) == expected


def test_zpaq_adaptive_mix_two_identical_inputs_matches_official_output(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "mix-two-identical-inputs-v1.zpaq"))
    assert opener is not None
    with opener:
        tree = opener.normalized_tree()
        expected = (FIXTURES / "input-v1" / "alpha.txt").read_bytes()
        assert [row["path"] for row in tree] == ["input-v1/alpha.txt"]
        assert tree[0]["sha256"] == hashlib.sha256(expected).hexdigest()
        assert opener.read_member_bytes("input-v1/alpha.txt") == expected


def test_zpaq_adaptive_mix_two_inputs_matches_official_output(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "adaptive-mix-two-inputs-rate24-v1.zpaq"))
    assert opener is not None
    with opener:
        tree = opener.normalized_tree()
        expected = (FIXTURES / "input-v1" / "alpha.txt").read_bytes()
        assert [row["path"] for row in tree] == ["alpha.txt"]
        assert tree[0]["sha256"] == hashlib.sha256(expected).hexdigest()
        assert opener.read_member_bytes("alpha.txt") == expected


def test_zpaq_adaptive_mix_matches_official_output(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "adaptive-mix-rate24-v1.zpaq"))
    assert opener is not None
    with opener:
        tree = opener.normalized_tree()
        expected = (FIXTURES / "input-v1" / "alpha.txt").read_bytes()
        assert [row["path"] for row in tree] == ["alpha.txt"]
        assert tree[0]["sha256"] == hashlib.sha256(expected).hexdigest()
        assert opener.read_member_bytes("alpha.txt") == expected


def test_zpaq_streaming_archive_with_trailing_zero_matches_official_output(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "stream-mix-rate0-v1.zpaq"))
    assert opener is not None
    with opener:
        assert opener.container_format() == "ZPAQ"
        tree = opener.normalized_tree()
        expected = (FIXTURES / "input-v1" / "alpha.txt").read_bytes()
        assert [row["path"] for row in tree] == ["alpha.txt"]
        assert tree[0]["sha256"] == hashlib.sha256(expected).hexdigest()
        assert opener.read_member_bytes("alpha.txt") == expected


def test_zpaq_streaming_archive_rejects_truncated_segment(peare_lib, tmp_path):
    source = FIXTURES / "stream-mix-rate0-v1.zpaq"
    truncated = tmp_path / "truncated.zpaq"
    truncated.write_bytes(source.read_bytes()[:-1])
    assert peare_lib.open_file(str(truncated)) is None


def test_zpaq_streaming_archive_lists_and_reads_multiple_files(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "stream-two-files-v1.zpaq"))
    assert opener is not None
    with opener:
        tree = opener.normalized_tree()
        expected = {
            "alpha.txt": (FIXTURES / "input-v1" / "alpha.txt").read_bytes(),
            "beta.txt": (FIXTURES / "input-v2" / "beta.txt").read_bytes(),
        }
        assert {row["path"] for row in tree} == set(expected)
        for row in tree:
            contents = expected[row["path"]]
            assert row["sha256"] == hashlib.sha256(contents).hexdigest()
            assert opener.read_member_bytes(row["path"]) == contents


def test_zpaq_self_extracting_stream_archive_matches_source(peare_lib):
    sfx = FIXTURES / "stream-sfx-stub-v1.sfx"
    assert hashlib.sha256(sfx.read_bytes()).hexdigest() == (
        "ce0e8506b0fe903fb58bdc2c81d55a4a9bf21796e872f6cccc303ed1b26e6663"
    )
    opener = peare_lib.open_file(str(sfx))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    with opener:
        expected = (FIXTURES / "input-v1" / "alpha.txt").read_bytes()
        tree = opener.normalized_tree()
        assert opener.container_format() == "ZPAQ"
        assert [row["path"] for row in tree] == ["alpha.txt"]
        assert tree[0]["sha256"] == hashlib.sha256(expected).hexdigest()
        assert opener.read_member_bytes("alpha.txt") == expected


@pytest.mark.parametrize("mode", ["tiny", "solid"])
def test_official_zpaq_600_legacy_mode_matches_source_files(peare_lib, mode):
    opener = peare_lib.open_file(
        str(FIXTURES / f"{mode}-mode-zpaq-6.00-source-v1.zpaq")
    )
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    with opener:
        old_alpha = (FIXTURES / "input-v1" / "alpha.txt").read_bytes()
        expected = {
            "alpha.txt": (FIXTURES / "input-v2" / "alpha.txt").read_bytes(),
            "beta.txt": (FIXTURES / "input-v2" / "beta.txt").read_bytes(),
        }
        tree = {row["path"]: row for row in opener.normalized_tree()}
        old_versions = [row for path, row in tree.items()
                        if path.startswith("alpha.txt [version ")]
        assert len(tree) == 3
        assert len(old_versions) == 1
        assert old_versions[0]["size"] == len(old_alpha)
        assert old_versions[0]["sha256"] == hashlib.sha256(old_alpha).hexdigest()
        assert opener.read_member_bytes(old_versions[0]["path"]) == old_alpha
        for path, payload in expected.items():
            assert tree[path]["size"] == len(payload)
            assert tree[path]["sha256"] == hashlib.sha256(payload).hexdigest()
            assert opener.read_member_bytes(path) == payload


def test_official_zpaq_600_journal_matches_all_source_versions(peare_lib):
    opener = peare_lib.open_file(
        str(FIXTURES / "journal-two-updates-zpaq-6.00-official-v1.zpaq")
    )
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    with opener:
        tree = opener.normalized_tree()
        by_path = {row["path"]: row for row in tree}
        old_alpha = (FIXTURES / "input-v1" / "alpha.txt").read_bytes()
        new_alpha = (FIXTURES / "input-v2" / "alpha.txt").read_bytes()
        beta = (FIXTURES / "input-v2" / "beta.txt").read_bytes()
        old_versions = [row for path, row in by_path.items()
                        if path.startswith("alpha.txt [version ")]

        assert len(tree) == 3
        assert by_path["alpha.txt"]["sha256"] == hashlib.sha256(new_alpha).hexdigest()
        assert len(old_versions) == 1
        assert old_versions[0]["sha256"] == hashlib.sha256(old_alpha).hexdigest()
        assert by_path["beta.txt"]["sha256"] == hashlib.sha256(beta).hexdigest()
        for path, payload in (("alpha.txt", new_alpha), ("beta.txt", beta),
                              (old_versions[0]["path"], old_alpha)):
            assert opener.read_member_bytes(path) == payload


def test_streaming_filename_that_looks_like_journal_block_is_a_file(peare_lib):
    opener = peare_lib.open_file(
        str(FIXTURES / "stream-jdc-lookalike-zpaq-6.00-v1.zpaq")
    )
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    with opener:
        expected = (FIXTURES / "input-v1" / "alpha.txt").read_bytes()
        tree = opener.normalized_tree()
        assert [row["path"] for row in tree] == [
            "jDC20261206112233d0000000001"
        ]
        assert tree[0]["size"] == len(expected)
        assert tree[0]["sha256"] == hashlib.sha256(expected).hexdigest()
        assert opener.read_member_bytes(tree[0]["path"]) == expected


def test_zpaq_model_free_streaming_archive_matches_official_output(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "stream-model-free-v1.zpaq"))
    assert opener is not None
    with opener:
        tree = opener.normalized_tree()
        expected = (FIXTURES / "input-v1" / "alpha.txt").read_bytes()
        assert [row["path"] for row in tree] == ["alpha.txt"]
        assert tree[0]["sha256"] == hashlib.sha256(expected).hexdigest()
        assert opener.read_member_bytes("alpha.txt") == expected


def test_zpaq_model_free_chunk_boundaries_match_official_writer(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "model-free-chunk-boundaries.zpaq"))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    with opener:
        tree = {row["path"]: row for row in opener.normalized_tree()}
        base = (FIXTURES / "input-endian-ambiguous-v1.bin").read_bytes()
        expected = {
            "input-65535.bin": base,
            "input-65536.bin": base + b"\x00",
            "input-65537.bin": base + b"\x00\x00",
        }

        assert set(tree) == set(expected)
        for path, payload in expected.items():
            assert tree[path]["size"] == len(payload)
            assert tree[path]["sha256"] == hashlib.sha256(payload).hexdigest()
            assert opener.read_member_bytes(path) == payload


def test_zpaq_model_free_endian_probe_requires_valid_following_marker(peare_lib):
    opener = peare_lib.open_file(
        str(FIXTURES / "stream-model-free-endian-ambiguous-v1.zpaq")
    )
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    with opener:
        expected = (FIXTURES / "input-endian-ambiguous-v1.bin").read_bytes()
        tree = opener.normalized_tree()
        assert [row["path"] for row in tree] == ["input.bin"]
        assert tree[0]["size"] == len(expected)
        assert tree[0]["sha256"] == hashlib.sha256(expected).hexdigest()
        assert opener.read_member_bytes("input.bin") == expected


def test_zpaq_level1_rejects_model_free_block(peare_lib, tmp_path):
    source = (FIXTURES / "stream-model-free-v1.zpaq").read_bytes()
    marker = source.find(b"zPQ")
    assert marker >= 0
    assert source[marker + 3] == 2
    damaged = bytearray(source)
    damaged[marker + 3] = 1
    path = tmp_path / "level1-model-free.zpaq"
    path.write_bytes(damaged)

    assert peare_lib.open_file(str(path)) is None


def test_zpaq_stock_method1_postprocessor_matches_official_output(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "pcomp-stock-method1-v1.zpaq"))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    with opener:
        tree = opener.normalized_tree()
        expected = (FIXTURES / "input-v1" / "alpha.txt").read_bytes()
        assert [row["path"] for row in tree] == ["alpha.txt"]
        assert tree[0]["size"] == len(expected)
        assert tree[0]["sha256"] == hashlib.sha256(expected).hexdigest()
        assert opener.read_member_bytes("alpha.txt") == expected


def test_zpaq_zpaql_long_branches_and_loop_match_official_output(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "vm-control-flow.zpaq"))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    with opener:
        tree = opener.normalized_tree()
        expected = (FIXTURES / "input-v1" / "alpha.txt").read_bytes()
        assert [row["path"] for row in tree] == ["alpha.txt"]
        assert tree[0]["size"] == len(expected)
        assert tree[0]["sha256"] == hashlib.sha256(expected).hexdigest()
        assert opener.read_member_bytes("alpha.txt") == expected


def test_zpaq_zpaql_branch_outcomes_match_official_output(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "vm-branch-outcomes.zpaq"))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    with opener:
        tree = opener.normalized_tree()
        expected = (FIXTURES / "input-v1" / "alpha.txt").read_bytes()
        assert [row["path"] for row in tree] == ["alpha.txt"]
        assert tree[0]["size"] == len(expected)
        assert tree[0]["sha256"] == hashlib.sha256(expected).hexdigest()
        assert opener.read_member_bytes("alpha.txt") == expected


def test_zpaq_zpaql_positive_relative_branch_limit_matches_official_output(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "vm-branch-offset-limits.zpaq"))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    with opener:
        tree = opener.normalized_tree()
        expected = (FIXTURES / "input-v1" / "alpha.txt").read_bytes()
        assert [row["path"] for row in tree] == ["alpha.txt"]
        assert tree[0]["size"] == len(expected)
        assert tree[0]["sha256"] == hashlib.sha256(expected).hexdigest()
        assert opener.read_member_bytes("alpha.txt") == expected


def test_zpaq_zpaql_opcode_families_match_official_output(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "vm-opcode-coverage-v1.zpaq"))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    with opener:
        tree = opener.normalized_tree()
        expected = (FIXTURES / "input-v1" / "alpha.txt").read_bytes()
        assert [row["path"] for row in tree] == ["alpha.txt"]
        assert tree[0]["size"] == len(expected)
        assert tree[0]["sha256"] == hashlib.sha256(expected).hexdigest()
        assert opener.read_member_bytes("alpha.txt") == expected


def test_zpaq_encrypted_archive_requires_password_and_matches_source(peare_lib):
    encrypted = FIXTURES / "encrypted-one-file.zpaq"
    assert peare_lib.open_file(str(encrypted)) is None
    assert peare_lib.last_open_status == 14

    opener = peare_lib.open_file(str(encrypted), password="peare-fixture-test-key")
    assert opener is not None
    with opener:
        tree = opener.normalized_tree()
        expected = (FIXTURES / "input-v1" / "alpha.txt").read_bytes()
        assert [row["path"] for row in tree] == ["encrypted.txt"]
        assert tree[0]["sha256"] == hashlib.sha256(expected).hexdigest()
        assert opener.read_member_bytes("encrypted.txt") == expected


def test_zpaq_encrypted_archive_reports_wrong_password(peare_lib):
    encrypted = FIXTURES / "encrypted-one-file.zpaq"
    assert peare_lib.open_file(str(encrypted), password="wrong-password") is None
    assert peare_lib.last_open_status == 15
