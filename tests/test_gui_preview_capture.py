import hashlib
import json
from pathlib import Path
import shutil
import subprocess

import pytest

from test_gui_archive_test import _qt_environment
from test_writer import _seven_zip_executable


ROOT = Path(__file__).resolve().parents[1]


@pytest.mark.parametrize("case", ["images", "overview", "font-samples", "font-sizes-narrow", "font-sizes-dpi", "invalid-font-tab",
                                  "invalid-frame", "escaping-path", "invalid-json", "clipped-font"])
def test_preview_capture_replays_real_controls(peare_gui_path, tmp_path, case):
    tool = _seven_zip_executable()
    if not tool:
        pytest.skip("Independent 7-Zip is required for the capture input")
    inputs = tmp_path / "inputs"
    inputs.mkdir()
    original = ROOT / "resources/filetypes/archive.ico"
    original_hash = hashlib.sha256(original.read_bytes()).digest()
    shutil.copyfile(original, inputs / "Archive.ico")
    shutil.copyfile(ROOT / "docs/user/RUNNING.md", inputs / "Notes.txt")
    if case in ("clipped-font", "font-samples", "font-sizes-narrow", "font-sizes-dpi", "invalid-font-tab"):
        shutil.copyfile(ROOT / "tests/abi_fonts/fixtures/spleen-12x24.bdf", inputs / "Font.bdf")
    source = tmp_path / "source.zip"
    made = subprocess.run([tool, "a", "-tzip", str(source), "."], cwd=inputs,
                          capture_output=True, timeout=30, check=False)
    assert made.returncode == 0, made.stdout + made.stderr
    source_hash = hashlib.sha256(source.read_bytes()).digest()
    exported = tmp_path / "exported"
    exported.mkdir()
    actions = [
        {"select": "Archive.ico", "preview": True, "panes": [350, 550],
         "tree": False, "frame": 0, "zoom": 800, "capture": "small.png"},
        {"frame": 5, "zoom": 100, "capture": "large.png"},
        {"export_png": str(exported)},
    ]
    if case == "invalid-frame":
        actions[0]["frame"] = 99
    elif case == "escaping-path":
        actions[0]["capture"] = "../escape.png"
    elif case == "clipped-font":
        actions = [{"select": "Font.bdf", "preview": True, "panes": [650, 250], "font_tab": 1,
                    "fully_visible": ["fontGlyphMapImage"], "capture": "font.png"}]
    elif case == "overview":
        actions = [{"select": "Archive.ico", "preview": True, "panes": [350, 930]},
                   {"image_tab": 1, "overview_images": 6, "capture": "overview.png"},
                   {"image_tab": 0, "frame": 5, "fit": True, "capture": "single.png"}]
    elif case in ("font-samples", "font-sizes-narrow", "font-sizes-dpi", "invalid-font-tab"):
        actions = [{"select": "Font.bdf", "preview": True, "panes": [300, 980]},
                   {"font_tab": 999 if case == "invalid-font-tab" else 0, "image_tab": 1,
                    "font_sizes": 4, "capture": "all-sizes.png"},
                   {"image_tab": 0, "frame": 0,
                    "fit": True, "image_fully_visible": True, "capture": "sample-small.png"},
                   {"frame": 3, "fit": True, "image_fully_visible": True, "capture": "sample-large.png"},
                   {"font_tab": 1, "capture": "glyph-map.png"}]
    manifest = tmp_path / "actions.json"
    manifest.write_text("[" if case == "invalid-json" else json.dumps(actions), encoding="utf-8")
    environment = _qt_environment(ROOT, peare_gui_path)
    environment["QT_SCALE_FACTOR"] = "1"
    environment["PEARE_GUI_TEST_WIDTH"] = "900"
    environment["PEARE_GUI_TEST_HEIGHT"] = "560"
    if case in ("clipped-font", "overview", "font-samples", "font-sizes-narrow", "font-sizes-dpi", "invalid-font-tab"):
        environment["PEARE_GUI_CAPTURE_FONT_POINTS"] = "12"
    if case in ("overview", "font-samples", "font-sizes-dpi", "invalid-font-tab"):
        environment["PEARE_GUI_TEST_WIDTH"] = "1280"
        environment["PEARE_GUI_TEST_HEIGHT"] = "880"
    if case == "font-sizes-dpi":
        environment["QT_SCALE_FACTOR"] = "1.5"
    environment["PEARE_PREVIEW_CAPTURE_ACTIONS"] = str(manifest)
    environment.pop("PEARE_PREVIEW_PASSWORD", None)
    result = subprocess.run([str(peare_gui_path), "--preview-resource", str(source), "Notes.txt",
                             str(tmp_path / "view.png")], cwd=tmp_path, env=environment,
                            capture_output=True, text=True, timeout=45, check=False)
    if case == "images":
        assert result.returncode == 0, result.stdout + result.stderr
        assert (tmp_path / "small.png").read_bytes() != (tmp_path / "large.png").read_bytes()
        assert len(list(exported.glob("*.png"))) == 6
    elif case == "overview":
        assert result.returncode == 0, result.stdout + result.stderr
        assert "GUI_CAPTURE_OVERVIEW images=6 visible=6" in result.stdout
        assert (tmp_path / "overview.png").read_bytes() != (tmp_path / "single.png").read_bytes()
    elif case in ("font-samples", "font-sizes-narrow", "font-sizes-dpi"):
        assert result.returncode == 0, result.stdout + result.stderr
        assert result.stdout.count("GUI_CAPTURE_IMAGE_FULLY_VISIBLE") == 2
        assert "GUI_CAPTURE_FONT_SIZES count=4 visible=4" in result.stdout
        for name in ("all-sizes.png", "sample-small.png", "sample-large.png", "glyph-map.png"):
            assert (tmp_path / name).is_file()
        assert (tmp_path / "sample-large.png").read_bytes() != (tmp_path / "glyph-map.png").read_bytes()
    else:
        assert result.returncode == 4, result.stdout + result.stderr
        assert "Offscreen preview capture actions failed" in result.stderr
        if case == "clipped-font":
            assert "Capture widget is clipped: fontGlyphMapImage" in result.stderr
            assert not (tmp_path / "font.png").exists()
        assert not (tmp_path.parent / "escape.png").exists()
        assert not list(exported.iterdir())
    assert hashlib.sha256(original.read_bytes()).digest() == original_hash
    assert hashlib.sha256(source.read_bytes()).digest() == source_hash
