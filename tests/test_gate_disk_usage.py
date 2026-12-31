import os
import subprocess

from check_gate_disk_usage import directory_bytes


def test_counts_logical_bytes_across_both_output_trees(tmp_path):
    a = tmp_path / "tmp"
    b = tmp_path / "output"
    (a / "nested").mkdir(parents=True)
    b.mkdir()
    (a / "nested" / "data.bin").write_bytes(b"abc")
    with (b / "sparse.bin").open("wb") as stream:
        stream.truncate(1024 * 1024)
    assert directory_bytes([a, b, tmp_path / "missing"]) == 1024 * 1024 + 3


def test_does_not_follow_directory_links(tmp_path):
    target = tmp_path / "target"
    target.mkdir()
    (target / "large.bin").write_bytes(b"x" * 4096)
    output = tmp_path / "output"
    output.mkdir()
    link = output / "link"
    if os.name == "nt":
        result = subprocess.run(["cmd.exe", "/d", "/c", "mklink", "/J", str(link), str(target)],
                                capture_output=True, text=True, check=False)
        assert result.returncode == 0, result.stdout + result.stderr
        assert directory_bytes([output]) == 0
    else:
        link.symlink_to(target, target_is_directory=True)
        assert directory_bytes([output]) == link.lstat().st_size
