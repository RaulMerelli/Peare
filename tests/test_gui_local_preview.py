import hashlib
import shutil
import subprocess
from pathlib import Path

import pytest

from test_gui_archive_test import _qt_environment

ROOT = Path(__file__).resolve().parents[1]


@pytest.mark.parametrize("relative,kind,frames", [
    ("resources/peare.png", "image", 1),
    ("resources/filetypes/archive.ico", "image", 6),
    ("resources/preview.gif", "image", 0),
    ("tests/abi_fonts/fixtures/4x6.ttf", "font", 0),
    ("tests/formats/7z/fixtures/README.md", "text", 0),
    ("tests/formats/7z/fixtures/explicit-directories.7z", "binary", 0),
])
@pytest.mark.parametrize("scale", ["1", "1.5"])
def test_local_selection_is_deferred_until_f3(peare_gui_path, tmp_path, relative, kind, frames, scale):
    original = ROOT / relative
    source = tmp_path / original.name
    shutil.copy2(original, source)
    expected_hash = hashlib.sha256(original.read_bytes()).hexdigest()
    environment = _qt_environment(ROOT, peare_gui_path)
    environment["QT_SCALE_FACTOR"] = scale
    result = subprocess.run(
        [str(peare_gui_path), "--gui-test-local-preview", str(source), kind,
         str(tmp_path / "after-preview.png")],
        capture_output=True, text=True, env=environment, timeout=90, check=False,
    )
    assert result.returncode == 0, result.stdout + result.stderr
    assert "Local selection deferred; F3 preview preserved folder context" in result.stdout
    if frames:
        assert f"Local preview images: {frames}" in result.stdout
    assert hashlib.sha256(source.read_bytes()).hexdigest() == expected_hash
    assert hashlib.sha256(original.read_bytes()).hexdigest() == expected_hash
