"""Capture concrete nested-resource and disk-editing workflows offscreen."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys

from PIL import Image, ImageOps


ROOT = Path(__file__).resolve().parents[1]
SIZE = (960, 660)
MAX_BYTES = 1_000_000


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run(arguments, cwd, environment):
    result = subprocess.run([str(value) for value in arguments], cwd=cwd, env=environment,
                            capture_output=True, timeout=120, check=False)
    if result.returncode:
        raise RuntimeError(result.stdout.decode(errors="replace") + result.stderr.decode(errors="replace"))
    return result.stdout


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, default=ROOT / "build-windows/Release/Peare.exe")
    parser.add_argument("--seven-zip", default=shutil.which("7z") or "C:/Program Files/7-Zip/7z.exe")
    parser.add_argument("--work-dir", type=Path, default=ROOT / "tmp/readme-showcase")
    parser.add_argument("--output", type=Path, default=ROOT / "resources/preview.gif")
    options = parser.parse_args()
    work = options.work_dir.resolve()
    if not work.is_relative_to((ROOT / "tmp").resolve()):
        parser.error("The working directory must be below the repository tmp directory")
    if work.exists():
        parser.error("Use a fresh working directory to keep earlier captures separate")
    executable = options.exe.resolve()
    if not executable.is_file() or not Path(options.seven_zip).is_file():
        parser.error("Build Peare and provide an independent 7-Zip executable")
    work.mkdir(parents=True)
    environment = {key: value for key, value in os.environ.items()
                   if not key.startswith(("PEARE_GUI_", "PEARE_PREVIEW_"))}
    environment.update(QT_QPA_PLATFORM="offscreen", QT_SCALE_FACTOR="1", PYTHONDONTWRITEBYTECODE="1",
                       PEARE_GUI_TEST_WIDTH="1280", PEARE_GUI_TEST_HEIGHT="880", PEARE_GUI_CAPTURE_FONT_POINTS="12",
                       PEARE_ENABLE_GUI_WRITER_TEST="1")
    plugin = executable.parent.parent / "test-plugins/platforms"
    if not (plugin / "qoffscreen.dll").is_file():
        parser.error("The Windows Qt offscreen plugin is missing")
    environment["QT_QPA_PLATFORM_PLUGIN_PATH"] = str(plugin)
    files = {
        "APP.EXE": ROOT / "tests/formats/pe/fixtures/MerelliBattleShip.exe",
        "FONT.BDF": ROOT / "tests/abi_fonts/fixtures/spleen-12x24.bdf",
        "ICONS.ICO": ROOT / "resources/filetypes/disk.ico",
        "README.TXT": ROOT / "docs/about/PROJECT_SCOPE.md",
    }
    originals = {str(path): digest(path) for path in files.values()}
    inputs = work / "inputs"
    inputs.mkdir()
    for name, original in files.items():
        shutil.copyfile(original, inputs / name)
    disk = work / "DISK.IMG"
    agent = [sys.executable, ROOT / "tools/peare_agent.py"]
    decoded = json.loads(run(agent + ["decode", inputs / "ICONS.ICO", "--kind", "images",
        "--output-dir", work / "decoded-icons"], ROOT, environment))["decoded"]
    icon_sizes = [Image.open(path).size for path in decoded]
    if set(icon_sizes) != Image.open(inputs / "ICONS.ICO").ico.sizes():
        raise RuntimeError("Decoded ICO sizes differ from the independent image reader")
    smallest = min(range(len(icon_sizes)), key=lambda index: icon_sizes[index][0] * icon_sizes[index][1])
    largest = max(range(len(icon_sizes)), key=lambda index: icon_sizes[index][0] * icon_sizes[index][1])
    arguments = agent + ["writer", "create", disk, "--format", "floppy", "--variant", "1.44m", "--filesystem", "fat12"]
    for name in files:
        arguments.extend(["--input", f"{inputs / name}={name}"])
    run(arguments, ROOT, environment)
    for name, original in files.items():
        if run([options.seven_zip, "x", "-so", disk, name], work, environment) != original.read_bytes():
            raise RuntimeError("Independent disk extraction differs: " + name)
    package = work / "Payload.zip"
    run([options.seven_zip, "a", "-tzip", package, disk.name], work, environment)
    archive = work / "Demo.7z"
    run([options.seven_zip, "a", "-t7z", archive, package.name, str(inputs / "README.TXT")], work, environment)
    protected = {str(path): digest(path) for path in [disk, package, archive]}
    scenes = []

    def scene(path, duration):
        scenes.append((path, duration))

    def capture(name, mode, source, arguments, actions=None):
        folder = work / name
        folder.mkdir()
        environment["PEARE_GUI_SETTINGS_FILE"] = str(folder / "Settings.ini")
        (folder / "Settings.ini").write_text("[GUI]\ndetails=true\n", encoding="ascii")
        environment.pop("PEARE_PREVIEW_CAPTURE_ACTIONS", None)
        if actions:
            manifest = folder / "actions.json"
            manifest.write_text(json.dumps(actions), encoding="utf-8")
            environment["PEARE_PREVIEW_CAPTURE_ACTIONS"] = str(manifest)
        print("Capture:", name, flush=True)
        run([executable, mode, source, *arguments, folder / "view.png"], work, environment)
        return folder

    prefix = "Payload.zip/DISK.IMG/"
    resource = prefix + "APP.EXE/.rsrc/RT_GROUP_ICON/#32512/#0/#32512"
    pngs = work / "Exported-icons"
    pngs.mkdir()
    actions = [
        {"select": prefix + "APP.EXE", "view": "tree", "panes": [420, 860], "capture": "03.png"},
        {"select": resource, "preview": True, "panes": [420, 860], "capture": "04.png"},
        {"select": prefix + "ICONS.ICO", "preview": True, "frame": smallest, "zoom": 800, "capture": "06.png"},
        {"frame": largest, "zoom": 100, "capture": "08.png"},
        {"export_png": str(pngs)},
        {"select": prefix + "FONT.BDF", "preview": True, "panes": [320, 960]},
        {"font_tab": 0, "image_tab": 1, "font_sizes": 4, "capture": "11.png"},
    ]
    nested = capture("nested", "--preview-resource", archive, ["README.TXT"], actions)
    scene(nested / "03.png", 2800)
    scene(nested / "04.png", 3800)
    scene(nested / "06.png", 2000)
    scene(nested / "08.png", 2200)
    exported = sorted(pngs.glob("*.png"))
    if sorted(Image.open(path).size for path in exported) != sorted(icon_sizes):
        raise RuntimeError("The GUI did not export every decoded ICO image")
    scene(nested / "11.png", 3800)
    search = work / "search.json"
    search.write_text(json.dumps({"width": 1280, "searches": [
        {"name": "README.TXT", "content": "Peare", "nested": True,
         "navigate": prefix + "README.TXT"}]}), encoding="utf-8")
    found = capture("search", "--gui-test-search", archive, [search, work / "search-report.json"])
    report = json.loads((work / "search-report.json").read_text(encoding="utf-8"))[0]
    if len(report["results"]) != 2 or not report["deferred"]:
        raise RuntimeError("Nested content search did not find the two expected text files")
    scene(found / "view.png", 3800)
    editable = work / "Editable.img"
    shutil.copyfile(disk, editable)
    writer = work / "writer.json"
    writer.write_text(json.dumps({"view": "details", "operations": [
        {"type": "create_directory", "name": "EXPORTS", "expect_present": "EXPORTS"},
        {"type": "add_files", "sources": [str(path) for path in exported], "destination": "EXPORTS"},
        {"type": "rename", "path": "README.TXT", "name": "GUIDE.TXT", "expect_present": "GUIDE.TXT"},
        {"type": "replace", "path": "GUIDE.TXT", "source": str(ROOT / "docs/user/RUNNING.md")},
        {"type": "delete", "path": "ICONS.ICO", "expect_absent": "ICONS.ICO"},
    ]}), encoding="utf-8")
    capture("write", "--gui-writer-test", editable, [writer, work / "writer-report.json"])
    after = capture("after", "--preview-resource", editable, ["GUIDE.TXT"], [
        {"select": "EXPORTS"},
        {"select": "GUIDE.TXT", "tree": False, "panes": [600, 680], "fit_columns": True, "capture": "changed.png"},
        {"select": "EXPORTS/" + exported[-1].name, "preview": True, "fit_columns": True, "capture": "added.png"},
    ])
    scene(after / "changed.png", 3200)
    scene(after / "added.png", 3400)
    expected = {"APP.EXE": files["APP.EXE"], "FONT.BDF": files["FONT.BDF"], "GUIDE.TXT": ROOT / "docs/user/RUNNING.md"}
    expected.update({"EXPORTS/" + path.name: path for path in exported})
    for name, original in expected.items():
        if run([options.seven_zip, "x", "-so", editable, name], work, environment) != original.read_bytes():
            raise RuntimeError("Independent edited-disk extraction differs: " + name)
    if any(digest(Path(path)) != value for path, value in dict(originals, **protected).items()):
        raise RuntimeError("An original input changed")
    frames = []
    for path, _ in scenes:
        frame = Image.new("RGB", SIZE, "#f0f3f4")
        image = ImageOps.contain(Image.open(path).convert("RGB"), SIZE, Image.Resampling.LANCZOS)
        frame.paste(image, ((SIZE[0] - image.width) // 2, (SIZE[1] - image.height) // 2))
        frames.append(frame)
    atlas = Image.new("RGB", (SIZE[0], SIZE[1] * len(frames)))
    for index, frame in enumerate(frames):
        atlas.paste(frame, (0, SIZE[1] * index))
    palette = atlas.quantize(colors=128, method=Image.Quantize.MEDIANCUT)
    indexed = [frame.quantize(palette=palette, dither=Image.Dither.NONE) for frame in frames]
    candidate = work / "preview.gif"
    indexed[0].save(candidate, save_all=True, append_images=indexed[1:], duration=[item[1] for item in scenes],
                    optimize=True, loop=0, disposal=1)
    animation = Image.open(candidate)
    if candidate.stat().st_size > MAX_BYTES or animation.n_frames != len(scenes):
        raise RuntimeError("GIF size budget or frame count failed")
    for index, frame in enumerate(indexed):
        animation.seek(index)
        if animation.convert("RGB").tobytes() != frame.convert("RGB").tobytes():
            raise RuntimeError("GIF frame pixels differ after decoding")
    sheet = Image.new("RGB", (1440, 330 * ((len(frames) + 2) // 3)), "white")
    for index, frame in enumerate(frames):
        sheet.paste(frame.resize((480, 330)), (480 * (index % 3), 330 * (index // 3)))
    sheet.save(work / "contact-sheet.png")
    shutil.copyfile(candidate, options.output)
    report = {"frames": len(frames), "bytes": candidate.stat().st_size, "size": SIZE,
              "duration_ms": sum(item[1] for item in scenes), "source_sha256": originals,
              "protected_sha256": protected, "executable_sha256": digest(executable)}
    (work / "capture-report.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(json.dumps({key: report[key] for key in ("frames", "bytes", "size", "duration_ms")}), flush=True)


if __name__ == "__main__":
    main()
