# Developer guide

## Source layout

| Path | Content |
|---|---|
| `src/app/` | GUI application |
| `src/opener/` | Opener library, C ABI, and container modules |
| `src/decoder/` | Decoder library, C ABI, and resource parsers |
| `src/writer/` | Writer library, C ABI, and write backends |
| `include/peare/` | Installed public headers |

Each library owns its public header source. CMake installs those headers under
`include/peare`.

The shared ABI types live in `src/opener/api/peare/peare_types.h`. The Opener
owns these types because it creates resources, contexts, and status values.
The Decoder also uses them.

## API implementation

The files below implement the exported C interfaces:

- `src/opener/api/Api.cpp`
- `src/decoder/api/Api.cpp`
- `src/writer/api/Api.cpp`

Keep private helpers beside the API that owns them.

## Component rules

- The Opener opens containers. It does not decode payloads.
- The Decoder reads payloads. It does not open containers.
- The Decoder does not link to the Opener.
- The Writer does not link to the Opener.
- The GUI calls the libraries through public C ABI headers.
- Public headers contain no Qt or C++ types.
- Do not enable `WINDOWS_EXPORT_ALL_SYMBOLS`.
- Keep exported symbols explicit and synchronized with public headers.
- Keep the original payload unchanged during decoding.

## Add a decoder

1. Add or update the parser under `src/decoder/resources`.
2. Add its route to `DecoderRoute`.
3. Keep the input payload unchanged.
4. Return images as PNG and text as UTF-8 through the C API.
5. Return `NOT_APPLICABLE` when the payload uses another format.
6. Return `DECODE_FAILED` when the format applies but the payload is invalid.
7. Add tests for routing, output data, and failure cases.

Use the supplied resource type and platform before payload detection. Use
RawDetect for standalone payloads or when context is absent.

## ABI ownership

Initialize each output before the function returns. Release returned memory
through the matching library function. Never release a library-owned pointer
with `free()`.

The public declarations define exported symbols. Keep each new symbol
intentional and document its ownership rules.

## XEX image decryption

`XexModule` decrypts supported encrypted XEX images before it runs the existing
basic or LZX reconstruction path. It reads the encrypted image key from XEX
security data.

The module tries the known retail and development master-key candidates. It
uses AES-128-CBC with a zero IV. For normal compression, it accepts a key only
when the XEX block SHA-1 chain passes.

The implementation is in `src/opener/modules/Crypto.cpp`. It uses the internal
AES-128-CBC code. It does not use an external cryptography library or console
hardware.

## Nested module detection

Detect embedded modules from binary signatures, not file extensions. For
example, an extensionless XEX resource can contain an `MZ` header and a later
`PE\0\0` signature. The Opener then opens the PE module and lists its sections
and resources.

## Add an Opener module

Follow the [Opener module guide](ADDING_OPENER.md). The `ModuleFactory` detects
each nested format. `OpenerSession` opens eligible payloads. Individual modules
expose their own payloads and do not open child containers.

## Add a Writer format

Follow the [Writer format guide](ADDING_WRITER.md). A request for Writer support
means complete CUD support for every advertised writable variant. The guide
covers create-from-zero, existing-target operations, ABI integration, and tests.

## Pre-release build

On a Linux build host, run:

```sh
./tools/build/build_linux.sh --arch x64 --clean
```

Make sure that the GUI links to all three libraries. The Decoder and Writer
must not link to the Opener.

## README preview

On Windows, capture the current GUI with an existing build, Pillow, and local 7-Zip:

```powershell
python tools/capture_gui_preview.py --seven-zip "C:/Program Files/7-Zip/7z.exe" --output tmp/readme-base.gif
```

The script uses the Qt offscreen plugin. It does not open desktop windows.
It copies tracked inputs into a fresh `tmp/readme-showcase` directory.
Use `--work-dir tmp/another-name` for another capture.
PeareWriter creates a demonstration FAT12 disk, and independent 7-Zip packages it inside ZIP and 7z.
Original inputs remain unchanged. Independent 7-Zip checks the original and edited disk payloads.
These captures demonstrate GUI workflows, not independent Reader compatibility.

The tour follows 7z, ZIP, FAT12, and PE resources in sequence.
Capture uses a 1280 x 880 window with larger text, then renders at 960 x 660.
Tree view keeps nested resource names visible. Disk editing uses the full Details list.
The GIF has no added titles or captions. Each scene shows a different state.
It changes ICO images and zoom, exports every decoded image, and displays a bitmap font's sample sentence.
Content search finds matching files at two nesting depths.
A separate disk copy shows directory creation, file addition, rename, replacement, and deletion.
It replaces `resources/preview.gif` only after decoded frames match and the file stays below 1 MB.
Capture reports and PNG frames stay in `tmp`, outside Git.
The screenshot inputs are project artwork, documentation, the tracked Battleship
executable, and the Spleen BDF font. Their fixture READMEs document their origins.
`PEARE_PREVIEW_CAPTURE_ACTIONS` supplies offscreen selection, view, pane, image,
zoom, scroll, and PNG-export steps to `--preview-resource`.
`fully_visible` rejects a capture when the named widget extends outside its scroll viewport.
`PEARE_GUI_CAPTURE_FONT_POINTS` sets the font size for offscreen capture modes only.
These controls are not a desktop automation interface.

Build the format tour from this eight-scene base:

```powershell
python tools/extend_gui_preview.py --base-tour tmp/readme-base.gif --work-dir tmp/readme-extra-formats
```

The input must be the eight-scene output of `capture_gui_preview.py`.
The extension keeps four base scenes and removes repeated icon inspection, export, and tiny glyph-map scenes.
The retained scenes keep their decoded pixels and frame durations.
The default font is the tracked Spleen 16x32 BDF, with provenance recorded in its fixture README.
Repeat `--font-source C:/samples/Script.fon` for additional authentic fonts or font containers.
Use different typefaces, not several encodings of the same small bitmap font.
Font captures show the full sample sentence, not the glyph map.
The capture checks that the rendered image fits inside the actual viewport.
Use `--opening-scene font-script.fon` to start with that captured font instead of the base navigation scene.
It also adds version metadata, ISO with nested XPRESS WIM, split WIM, and binary content search.
Independent 7-Zip checks the generated ISO and WIM payloads.
Split WIM inputs come from the tracked independent fixtures.
Use `--os2-module C:/samples/OS2/pmfile.exe` for an OS/2 bitmap-array resource example.
The default resource is `RT_BITMAP #771`; change it with `--os2-resource` for another sample.
The resource must contain at least four decoded images. The module is not bundled with Peare.
Use `--os2-array C:/samples/OS2/example.bmp` for an authentic standalone array.
The array must have a BA signature and at least two decoded images.
The **All images** view shows the array together, not repeated single-image selections.
The resource capture checks the image count and verifies that every thumbnail fits in the viewport.
A shared palette reduces frame differences without reducing output dimensions.
The combined GIF stays below 1 MB. Capture reports record input hashes and scene sources.

To add scenes to an approved tour, use `tools/expand_gui_preview.py`.
Provide `--approved-tour`, its `--approved-report`, a `--timing-reference` GIF, and a local JSON `--plan`.
Use a fresh `--work-dir` below `tmp`. Set `--output` to a temporary candidate before publication.
The plan lists `scenes` with `name`, `source`, `resource`, and replay `actions`.
Use `gui_resource` when the GUI path includes a language suffix that differs from the ABI resource path.
Optional `glyph_inputs` are authentic font paths; `$glyphs` selects their independently checked ZIP container.
The tool retains every approved scene. Only font samples are recaptured to show all four sizes.
Other approved frames keep their decoded pixels exactly. New scenes are appended.
It checks full sample bounds, glyph-map bounds, source hashes, decoded frames, and frame durations.
The frame interval and full loop are no slower than the timing reference.
The output cannot exceed the reference GIF's file size.
