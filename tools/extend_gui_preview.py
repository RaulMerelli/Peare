"""Build a balanced format tour from the compact offscreen GUI captures."""

import argparse
import json
import os
from pathlib import Path
import shutil
import sys

from PIL import Image, ImageDraw, ImageOps

from capture_gui_preview import MAX_BYTES, ROOT, SIZE, digest, run


def tour_palette(frames, colors):
    # Keep sparse artwork colors in mostly neutral GUI frames.
    accents = set()
    for frame in frames:
        local = frame.quantize(colors=64, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
        values = local.getpalette()
        for offset in range(0, len(values), 3):
            color = tuple(values[offset:offset + 3])
            if max(color) - min(color) >= 24:
                accents.add(color)
    swatch_rows = (len(accents) + 14) // 15
    source = Image.new("RGB", (240, 165 * len(frames) + 16 * swatch_rows), "white")
    for index, frame in enumerate(frames):
        source.paste(frame.resize((240, 165)), (0, 165 * index))
    draw = ImageDraw.Draw(source)
    for index, color in enumerate(sorted(accents)):
        x, y = (index % 15) * 16, 165 * len(frames) + (index // 15) * 16
        draw.rectangle((x, y, x + 15, y + 15), fill=color)
    return source.quantize(colors=colors, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)


def set_opening_frame(path, opening):
    frames, durations = [], []
    with Image.open(path) as original:
        for index in range(original.n_frames):
            original.seek(index)
            frames.append(original.convert("RGB").copy())
            durations.append(original.info["duration"])
    order = [opening] + [index for index in range(len(frames)) if index != opening]
    indexed = [frames[index].quantize(colors=256, dither=Image.Dither.NONE) for index in order]
    indexed[0].save(path, save_all=True, append_images=indexed[1:], optimize=False,
                    duration=[durations[index] for index in order], loop=0, disposal=1)
    with Image.open(path) as result:
        if result.n_frames != len(order) or path.stat().st_size > MAX_BYTES:
            raise RuntimeError("Reordered GIF size or frame count differs")
        for position, index in enumerate(order):
            result.seek(position)
            if result.convert("RGB").tobytes() != frames[index].tobytes() or result.info["duration"] != durations[index]:
                raise RuntimeError("Reordering changed a GIF frame")
    return order


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--base-tour", type=Path, required=True)
    parser.add_argument("--output", type=Path, default=ROOT / "resources/preview.gif")
    parser.add_argument("--exe", type=Path, default=ROOT / "build-windows/Release/Peare.exe")
    parser.add_argument("--work-dir", type=Path, default=ROOT / "tmp/readme-extra-formats")
    parser.add_argument("--seven-zip", default=shutil.which("7z") or "C:/Program Files/7-Zip/7z.exe")
    parser.add_argument("--os2-module", type=Path, default=os.environ.get("PEARE_GUI_OS2_ICON_SOURCE"),
                        help="Authentic OS/2 module containing a bitmap-array resource")
    parser.add_argument("--os2-array", type=Path,
                        help="Authentic OS/2 bitmap array with multiple decoded images")
    parser.add_argument("--os2-resource", default=".rsrc/RT_BITMAP/#771",
                        help="Bitmap array resource inside the OS/2 module")
    parser.add_argument("--font-source", action="append", type=Path, default=[],
                        help="Additional authentic font or font container; repeat for different faces")
    parser.add_argument("--opening-scene", help="Start on this named captured scene without changing its pixels")
    options = parser.parse_args()
    work = options.work_dir.resolve()
    if work.exists() or not work.is_relative_to((ROOT / "tmp").resolve()):
        parser.error("Use a fresh working directory below the repository tmp directory")
    base = Image.open(options.base_tour)
    if base.n_frames != 8 or base.size != SIZE:
        parser.error("Provide the eight-scene base produced by capture_gui_preview.py")
    frames, durations = [], []
    retained = [0, 1, 5, 6]
    for index in retained:
        base.seek(index)
        frames.append(base.convert("RGB").copy())
        durations.append(base.info["duration"])
    base.close()
    base_hash = digest(options.base_tour)
    work.mkdir(parents=True)
    shutil.copyfile(options.base_tour, work / "base.gif")
    executable = options.exe.resolve()
    environment = {key: value for key, value in os.environ.items()
                   if not key.startswith(("PEARE_GUI_", "PEARE_PREVIEW_"))}
    environment.update(QT_QPA_PLATFORM="offscreen", QT_SCALE_FACTOR="1", PYTHONDONTWRITEBYTECODE="1",
                       QT_QPA_PLATFORM_PLUGIN_PATH=str(executable.parent.parent / "test-plugins/platforms"),
                       PEARE_GUI_TEST_WIDTH="1280", PEARE_GUI_TEST_HEIGHT="880", PEARE_GUI_CAPTURE_FONT_POINTS="12")
    agent = [sys.executable, ROOT / "tools/peare_agent.py"]
    sources = {}
    records = []

    def remember(path):
        sources[str(path)] = digest(path)
        return path

    def inspect(path, depth=5):
        return json.loads(run(agent + ["inspect", path, "--max-depth", str(depth)], ROOT, environment))["resources"]

    def capture(name, source, resource, actions, duration=3000):
        folder = work / name
        folder.mkdir()
        manifest = folder / "actions.json"
        manifest.write_text(json.dumps(actions), encoding="utf-8")
        environment["PEARE_PREVIEW_CAPTURE_ACTIONS"] = str(manifest)
        environment["PEARE_GUI_SETTINGS_FILE"] = str(folder / "Settings.ini")
        print("Capture:", name, flush=True)
        command = [executable, "--preview-resource", source, resource, folder / "view.png"]
        run(command, work, environment)
        for step in actions:
            if not step.get("capture"):
                continue
            records.append({"name": name, "source": str(source), "resource": resource,
                            "capture": step["capture"], "actions": step})
            image = ImageOps.contain(Image.open(folder / step["capture"]).convert("RGB"), SIZE, Image.Resampling.LANCZOS)
            frame = Image.new("RGB", SIZE, "#f0f3f4")
            frame.paste(image, ((SIZE[0] - image.width) // 2, (SIZE[1] - image.height) // 2))
            frames.append(frame)
            durations.append(duration)

    font_inputs = [remember(ROOT / "tests/abi_fonts/fixtures/spleen-16x32.bdf")]
    font_inputs.extend(remember(path.resolve()) for path in options.font_source)
    font_names = [path.name for path in font_inputs]
    if len(set(font_names)) != len(font_names):
        raise RuntimeError("Font source filenames must be unique")
    fonts = work / "Font-formats.zip"
    run([options.seven_zip, "a", "-tzip", fonts] + font_inputs, work, environment)
    remember(fonts)
    for name, original in zip(font_names, font_inputs):
        if run([options.seven_zip, "x", "-so", fonts, name], work, environment) != original.read_bytes():
            raise RuntimeError("Independent font extraction differs: " + name)
    font_resources = inspect(fonts, 3)
    for name in font_names:
        resource = name
        if name.lower().endswith(".fon"):
            resource = next(row["path"] for row in font_resources if row["path"].startswith(name + "/")
                            and row["type"] == "RT_FONT")
        elif name.lower().endswith(".dfont"):
            resource = next(row["path"] for row in font_resources if row["path"].startswith(name + "/")
                            and row["type"] == "NFNT")
        capture("font-" + name, fonts, resource, [{"view": "tree", "panes": [350, 930], "preview": True},
            {"font_tab": 0, "image_tab": 1, "font_sizes": 4,
             "fully_visible": ["fontSamplesOverview"], "capture": "scene.png"}], 3400)

    if options.os2_array:
        array = remember(options.os2_array.resolve())
        if array.read_bytes()[:2] != b"BA":
            raise RuntimeError("The OS/2 array does not have a BA signature")
        decoded = json.loads(run(agent + ["decode", array, "--kind", "images",
            "--output-dir", work / "array-decoded"], ROOT, environment))["decoded"]
        if len(decoded) < 2:
            raise RuntimeError("Provide an OS/2 array with multiple decoded images")
        archive = work / "OS2-bitmap-array.zip"
        run([options.seven_zip, "a", "-tzip", archive, array], work, environment)
        if run([options.seven_zip, "x", "-so", archive, array.name], work, environment) != array.read_bytes():
            raise RuntimeError("Independent bitmap-array extraction differs")
        remember(archive)
        capture("os2-bitmap-array", archive, array.name, [
            {"view": "tree", "panes": [350, 930], "image_tab": 1, "capture": "scene.png"}], 3800)

    executable_sample = remember(ROOT / "tests/formats/pe/fixtures/MerelliBattleShip.exe")
    capture("version", executable_sample, ".rsrc/RT_VERSION/#1/#0/#1", [
        {"view": "tree", "panes": [420, 860], "capture": "scene.png"}])
    if options.os2_module:
        module = remember(options.os2_module.resolve())
        for name, resource, kind in [("os2-bitmap", options.os2_resource, "RT_BITMAP")]:
            raw = work / (name + ".bin")
            run(agent + ["extract", module, resource, raw], ROOT, environment)
            decoded = json.loads(run(agent + ["decode", raw, "--kind", "images", "--output-dir", work / (name + "-decoded"),
                "--platform", "OS/2", "--type", kind], ROOT, environment))["decoded"]
            if len(decoded) < 4:
                raise RuntimeError("Provide a bitmap array with at least four images")
            capture(name, module, resource, [{"view": "tree", "panes": [420, 860],
                "image_tab": 1, "overview_images": len(decoded), "capture": "scene.png"}], 3800)

    artwork = remember(ROOT / "resources/ui/icons.png")
    guide = remember(ROOT / "docs/user/RUNNING.md")
    wim = work / "Contents.wim"
    run(agent + ["writer", "create", wim, "--format", "wim", "--variant", "xpress",
        "--input", f"{artwork}=Artwork/UI-icons.png", "--input", f"{guide}=Docs/Guide.txt",
        "--input", f"{executable_sample}=Tools/Battleship.exe"], ROOT, environment)
    for member, original in [("Artwork/UI-icons.png", artwork), ("Docs/Guide.txt", guide),
                             ("Tools/Battleship.exe", executable_sample)]:
        if run([options.seven_zip, "x", "-so", wim, member], work, environment) != original.read_bytes():
            raise RuntimeError("Independent WIM payload differs: " + member)
    iso = work / "Showcase.iso"
    run(agent + ["writer", "create", iso, "--format", "iso", "--variant", "joliet",
        "--input", f"{wim}=Images/Contents.wim", "--input", f"{guide}=Docs/Guide.txt"], ROOT, environment)
    if run([options.seven_zip, "x", "-so", iso, "Images/Contents.wim"], work, environment) != wim.read_bytes():
        raise RuntimeError("Independent ISO extraction differs")
    remember(wim)
    remember(iso)
    resources = inspect(iso)
    wim_path = next(row["path"] for row in resources if row["name"].lower() == "contents.wim")
    guide_path = next(row["path"] for row in resources if row["name"] == "Guide.txt")
    capture("optical-image", iso, guide_path, [
        {"select": wim_path, "view": "tree", "panes": [520, 760], "capture": "scene.png"}], 2600)

    parts = work / "Split-image"
    parts.mkdir()
    for name in ["wim-small.swm", "wim-small2.swm"]:
        original = remember(ROOT / "tests/formats/wim/fixtures" / name)
        shutil.copyfile(original, parts / name)
    split = parts / "wim-small2.swm"
    text_path = next(row["path"] for row in inspect(split, 2)
                     if not row.get("is_container") and row.get("size", 0))
    capture("split-wim", split, text_path, [{"view": "tree", "panes": [420, 860], "capture": "scene.png"}])

    search_folder = work / "binary-search"
    search_folder.mkdir()
    scenario = search_folder / "search.json"
    scenario.write_text(json.dumps({"width": 1280, "searches": [
        {"name": "Battleship.exe", "content": "4d 5a", "encoding": 4, "nested": True}]}), encoding="utf-8")
    environment.pop("PEARE_PREVIEW_CAPTURE_ACTIONS", None)
    report_path = search_folder / "report.json"
    print("Capture: binary search", flush=True)
    run([executable, "--gui-test-search", iso, scenario, report_path, search_folder / "scene.png"], work, environment)
    result = json.loads(report_path.read_text())[0]
    if len(result["results"]) != 1 or result["results"][0]["offset"] != 0:
        raise RuntimeError("Nested binary signature search differs")
    frame = Image.new("RGB", SIZE, "#f0f3f4")
    image = ImageOps.contain(Image.open(search_folder / "scene.png").convert("RGB"), SIZE, Image.Resampling.LANCZOS)
    frame.paste(image, ((SIZE[0] - image.width) // 2, (SIZE[1] - image.height) // 2))
    frames.append(frame)
    durations.append(3200)
    records.append({"name": "binary-search", "source": str(iso)})

    if any(digest(Path(path)) != value for path, value in sources.items()):
        raise RuntimeError("A source changed during capture")
    output = work / "extended.gif"
    for colors in [256, 192, 128]:
        palette = tour_palette(frames[len(retained):], colors)
        indexed = [frame.quantize(colors=128, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
                   if index < len(retained) else frame.quantize(palette=palette, dither=Image.Dither.NONE)
                   for index, frame in enumerate(frames)]
        indexed[0].save(output, save_all=True, append_images=indexed[1:], optimize=False,
                        duration=durations, loop=0, disposal=1)
        if output.stat().st_size <= MAX_BYTES:
            break
    decoded = Image.open(output)
    if decoded.n_frames != len(frames) or decoded.size != SIZE or output.stat().st_size > MAX_BYTES:
        raise RuntimeError("GIF size or frame count differs")
    for index, expected in enumerate(indexed):
        decoded.seek(index)
        actual = decoded.convert("RGB").tobytes()
        if actual != expected.convert("RGB").tobytes() or (index < len(retained) and actual != frames[index].tobytes()):
            raise RuntimeError("A GIF frame changed during encoding")
        if decoded.info["duration"] != durations[index]:
            raise RuntimeError("A frame duration changed")
    decoded.close()
    order = list(range(len(frames)))
    if options.opening_scene:
        scene = next(index for index, record in enumerate(records) if record["name"] == options.opening_scene)
        order = set_opening_frame(output, len(retained) + scene)
    sheet = Image.new("RGB", (1440, 330 * ((len(frames) + 2) // 3)), "white")
    for index, source_index in enumerate(order):
        image = frames[source_index]
        sheet.paste(image.resize((480, 330)), (480 * (index % 3), 330 * (index // 3)))
    sheet.save(work / "contact-sheet.png")
    report = {"base_sha256": base_hash, "preserved_frames": retained, "font_samples": font_names,
              "frames": len(frames), "bytes": output.stat().st_size, "added_frame_colors": colors,
              "duration_ms": sum(durations), "sources_sha256": sources, "scenes": records,
              "executable_sha256": digest(executable), "playback_order": order}
    (work / "capture-report.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    shutil.copyfile(output, options.output)
    print(json.dumps({key: report[key] for key in ["frames", "bytes", "duration_ms", "preserved_frames"]}), flush=True)


if __name__ == "__main__":
    main()
