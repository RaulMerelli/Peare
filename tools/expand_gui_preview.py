"""Expand an approved GUI tour without discarding its existing scenes."""

import argparse
import json
import os
from pathlib import Path
import shutil
import sys

from PIL import Image, ImageOps

from capture_gui_preview import ROOT, SIZE, digest, run
from extend_gui_preview import tour_palette

def encode_gif(frames, preserved, interval, maximum_bytes, output):
    added = [frame for frame, keep in zip(frames, preserved) if not keep]
    for colors in [256, 192, 128, 96, 64]:
        palette = tour_palette(added, colors)
        indexed = [frame.quantize(colors=256, dither=Image.Dither.NONE) if keep else
                   frame.quantize(palette=palette, dither=Image.Dither.NONE)
                   for frame, keep in zip(frames, preserved)]
        indexed[0].save(output, save_all=True, append_images=indexed[1:], duration=interval,
                        loop=0, disposal=1, optimize=False)
        if output.stat().st_size <= maximum_bytes:
            break
    with Image.open(output) as result:
        if result.n_frames != len(frames) or result.size != SIZE or output.stat().st_size > maximum_bytes:
            raise RuntimeError("Expanded GIF exceeds the original GIF size or has missing frames")
        for index, expected in enumerate(indexed):
            result.seek(index)
            actual = result.convert("RGB").tobytes()
            if actual != expected.convert("RGB").tobytes() or (preserved[index] and actual != frames[index].tobytes()):
                raise RuntimeError("A GIF frame changed during encoding")
            if result.info["duration"] != interval:
                raise RuntimeError("A GIF frame duration differs from the reference")
    return colors

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--approved-tour", type=Path, required=True)
    parser.add_argument("--approved-report", type=Path, required=True)
    parser.add_argument("--timing-reference", type=Path, required=True)
    parser.add_argument("--plan", type=Path, required=True)
    parser.add_argument("--work-dir", type=Path, required=True)
    parser.add_argument("--output", type=Path, default=ROOT / "resources/preview.gif")
    parser.add_argument("--exe", type=Path, default=ROOT / "build-windows/Release/Peare.exe")
    parser.add_argument("--seven-zip", default="C:/Program Files/7-Zip/7z.exe")
    options = parser.parse_args()
    work = options.work_dir.resolve()
    if work.exists() or not work.is_relative_to((ROOT / "tmp").resolve()):
        parser.error("Use a fresh working directory below the repository tmp directory")
    previous = json.loads(options.approved_report.read_text())
    plan = json.loads(options.plan.read_text())
    with Image.open(options.timing_reference) as reference:
        intervals = []
        for index in range(reference.n_frames):
            reference.seek(index)
            intervals.append(reference.info["duration"])
    interval = int(sum(intervals) / len(intervals) / 10) * 10
    reference_interval = interval
    if interval <= 0:
        parser.error("The timing reference has no usable frame durations")
    frames, records, preserved = [], [], []
    with Image.open(options.approved_tour) as approved:
        for index in range(approved.n_frames):
            approved.seek(index)
            frames.append(approved.convert("RGB").copy())
            if "approved_frames" in previous:
                scene = previous["scenes"][index]
            else:
                original_index = previous.get("playback_order", list(range(approved.n_frames)))[index]
                scene_index = original_index - len(previous["preserved_frames"])
                scene = previous["scenes"][scene_index] if scene_index >= 0 else {"name": "base-" + str(original_index)}
            records.append(dict(scene, approved_frame=index))
            preserved.append(not scene["name"].startswith("font-"))
    work.mkdir(parents=True)
    shutil.copyfile(options.approved_tour, work / "approved.gif")
    sources = dict(previous["sources_sha256"])
    executable = options.exe.resolve()
    environment = {key: value for key, value in os.environ.items()
                   if not key.startswith(("PEARE_GUI_", "PEARE_PREVIEW_"))}
    environment.update(QT_QPA_PLATFORM="offscreen", QT_SCALE_FACTOR="1", PYTHONDONTWRITEBYTECODE="1",
                       QT_QPA_PLATFORM_PLUGIN_PATH=str(executable.parent.parent / "test-plugins/platforms"),
                       PEARE_GUI_TEST_WIDTH="1280", PEARE_GUI_TEST_HEIGHT="880", PEARE_GUI_CAPTURE_FONT_POINTS="12")

    def remember(path):
        sources[str(path)] = digest(path)
        return path

    def capture(scene):
        source = remember(Path(scene["source"]).resolve())
        folder = work / scene["name"]
        folder.mkdir()
        actions = folder / "actions.json"
        actions.write_text(json.dumps(scene["actions"]), encoding="utf-8")
        environment["PEARE_PREVIEW_CAPTURE_ACTIONS"] = str(actions)
        environment["PEARE_GUI_SETTINGS_FILE"] = str(folder / "Settings.ini")
        print("Capture:", scene["name"], flush=True)
        resource = scene.get("gui_resource", scene["resource"])
        run([executable, "--preview-resource", source, resource, folder / "view.png"], work, environment)
        image = ImageOps.contain(Image.open(folder / "scene.png").convert("RGB"), SIZE, Image.Resampling.LANCZOS)
        frame = Image.new("RGB", SIZE, "#f0f3f4")
        frame.paste(image, ((SIZE[0] - image.width) // 2, (SIZE[1] - image.height) // 2))
        return frame

    approved_count = len(frames)
    for index, scene in enumerate(records):
        if not scene["name"].startswith("font-"):
            continue
        scene["actions"] = [{"view": "tree", "panes": [350, 930], "preview": True},
                            {"font_tab": 0, "image_tab": 1, "font_sizes": 4,
                             "fully_visible": ["fontSamplesOverview"], "capture": "scene.png"}]
        frames[index] = capture(scene)

    if plan.get("glyph_inputs"):
        inputs = [remember(Path(path).resolve()) for path in plan["glyph_inputs"]]
        archive = work / "Symbol-fonts.zip"
        run([options.seven_zip, "a", "-tzip", archive] + inputs, work, environment)
        for source in inputs:
            if run([options.seven_zip, "x", "-so", archive, source.name], work, environment) != source.read_bytes():
                raise RuntimeError("Independent glyph-font extraction differs")
        remember(archive)
    for scene in plan["scenes"]:
        if scene["source"] == "$glyphs":
            scene["source"] = str(archive)
        frames.append(capture(scene))
        records.append(scene)
        preserved.append(False)

    if any(digest(Path(path)) != value for path, value in sources.items()):
        raise RuntimeError("A source changed during capture")
    interval = min(interval, int(sum(intervals) / len(frames) / 10) * 10)
    if interval <= 0:
        raise RuntimeError("There are too many scenes for the timing reference")
    output = work / "candidate.gif"
    maximum_bytes = options.timing_reference.stat().st_size
    colors = encode_gif(frames, preserved, interval, maximum_bytes, output)
    sheet = Image.new("RGB", (1440, 330 * ((len(frames) + 2) // 3)), "white")
    with Image.open(output) as result:
        for index in range(len(frames)):
            result.seek(index)
            sheet.paste(result.convert("RGB").resize((480, 330)), (480 * (index % 3), 330 * (index // 3)))
    sheet.save(work / "contact-sheet.png")
    report = {"approved_sha256": digest(options.approved_tour), "reference_sha256": digest(options.timing_reference),
              "approved_frames": approved_count, "frames": len(frames), "frame_ms": interval,
              "reference_frame_ms": reference_interval, "reference_duration_ms": sum(intervals),
              "duration_ms": interval * len(frames), "bytes": output.stat().st_size, "maximum_bytes": maximum_bytes,
              "retained_exactly": [index for index, keep in enumerate(preserved) if keep],
              "replaced_font_frames": [index for index in range(approved_count) if not preserved[index]],
              "added_frame_colors": colors, "sources_sha256": sources, "scenes": records,
              "executable_sha256": digest(executable)}
    (work / "capture-report.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    if output.resolve() != options.output.resolve():
        shutil.copyfile(output, options.output)
    print(json.dumps({key: report[key] for key in ["approved_frames", "frames", "frame_ms", "bytes"]}), flush=True)

if __name__ == "__main__":
    main()
