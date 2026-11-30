import hashlib
import json
import struct
import subprocess
import sys
from pathlib import Path

import pytest

from test_gui_archive_test import _qt_environment

ROOT = Path(__file__).resolve().parents[1]


@pytest.mark.parametrize("source_name", ["peare.png", "filetypes/archive.ico"])
@pytest.mark.parametrize("width,scale", [(900, "1"), (1280, "1"), (900, "1.5")])
def test_standalone_image_fit_zoom_and_pan(peare_gui_path, tmp_path, width, scale, source_name):
    source = ROOT / "resources" / source_name
    payload = source.read_bytes()
    frames = 1
    if source.suffix == ".ico":
        _, _, frames = struct.unpack_from("<HHH", payload)
        sizes = []
        for index in range(frames):
            entry = struct.unpack_from("<BBBBHHII", payload, 6 + index * 16)
            sizes.append((entry[0] or 256, entry[1] or 256))
        expected_dimensions = max(sizes, key=lambda size: size[0] * size[1])
    else:
        expected_dimensions = struct.unpack(">II", payload[16:24])
    expected_hash = hashlib.sha256(payload).hexdigest()
    environment = _qt_environment(ROOT, peare_gui_path)
    environment["PEARE_GUI_TEST_WIDTH"] = str(width)
    environment["QT_SCALE_FACTOR"] = scale
    export_path = tmp_path / ("layers" if frames > 1 else "converted.png")
    if frames > 1:
        export_path.mkdir()
    environment["PEARE_GUI_TEST_EXPORT_PATH"] = str(export_path)
    result = subprocess.run(
        [str(peare_gui_path), "--gui-test-image", str(source), str(tmp_path / "preview.png")],
        capture_output=True, text=True, env=environment, timeout=60, check=False,
    )
    assert result.returncode == 0, result.stdout + result.stderr
    assert f"Image dimensions: {expected_dimensions[0]} x {expected_dimensions[1]}" in result.stdout
    assert f"Image frames: {frames}" in result.stdout
    assert "GUI image fit, actual size, zoom and pan checks passed" in result.stdout
    assert "GUI converted export completed" in result.stdout
    exported = sorted(export_path.glob("*.png")) if frames > 1 else [export_path]
    assert len(exported) == frames
    exported_sizes = [struct.unpack(">II", path.read_bytes()[16:24]) for path in exported]
    assert sorted(exported_sizes) == sorted(sizes if frames > 1 else [expected_dimensions])
    assert hashlib.sha256(source.read_bytes()).hexdigest() == expected_hash


@pytest.mark.parametrize("width", [900, 1280])
def test_resource_image_controls_and_metadata(peare_gui_path, tmp_path, width):
    environment = _qt_environment(ROOT, peare_gui_path)
    environment["PEARE_GUI_TEST_WIDTH"] = str(width)
    environment["PEARE_GUI_TEST_HEIGHT"] = "560" if width == 900 else "800"
    result = subprocess.run(
        [sys.executable, str(ROOT / "tests/run_gui_preview_tests.py"),
         "--exe", str(peare_gui_path), "--manifest",
         str(ROOT / "tests/formats/pe/gui-image-preview-cases.json"),
         "--output-dir", str(tmp_path / "resource-preview")],
        capture_output=True, text=True, env=environment, timeout=90, check=False,
    )
    assert result.returncode == 0, result.stdout + result.stderr
    assert "1 passed, 0 failed" in result.stdout


def test_persistent_archive_image_workflow_has_bounded_ui_objects(peare_gui_path, tmp_path):
    archive = ROOT / "tests/formats/7z/fixtures/explicit-directories.7z"
    image = ROOT / "resources/peare.png"
    source_hashes = [hashlib.sha256(path.read_bytes()).hexdigest() for path in [archive, image]]
    scenario = tmp_path / "workflow.json"
    scenario.write_text(json.dumps({
        "resource_path": "nested/settings.ini", "iterations": 32,
        "expected_sha256": "6a26f9b09f8614b865c066e504db2b104bca45e7bcc43f502dfabda1d0d84632",
    }), encoding="utf-8")
    report_path = tmp_path / "workflow-report.json"
    result = subprocess.run(
        [str(peare_gui_path), "--gui-workflow-test", str(archive), str(image), str(scenario),
         str(report_path), str(tmp_path / "workflow.png")],
        capture_output=True, text=True, env=_qt_environment(ROOT, peare_gui_path),
        timeout=180, check=False,
    )
    assert result.returncode == 0, result.stdout + result.stderr
    report = json.loads(report_path.read_text(encoding="utf-8"))
    assert len(report["samples"]) == 32
    baseline = report["samples"][4]
    for sample in report["samples"][5:]:
        assert sample["scenes"] == 1
        assert sample["widgets"] <= baseline["widgets"] + 8
        assert sample["objects"] <= baseline["objects"] + 16
    assert [hashlib.sha256(path.read_bytes()).hexdigest() for path in [archive, image]] == source_hashes
