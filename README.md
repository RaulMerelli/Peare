# Peare

**Portable Extractor of Archives, Resources, and Executables**

<p align="center">
  <img src="resources/peare.png" alt="Peare icon" width="192">
</p>

<p align="center">
  <img src="resources/preview.gif" alt="Peare: archive navigation, nested disks, resource previews, search, extraction, and archive editing" width="900">
</p>

The tour covers nested archives and disks, Windows and OS/2 resources, colored bitmaps,
font samples and glyph maps, ISO, and WIM images. It also shows content search and disk editing.

<p align="center">
  <a href="https://github.com/RaulMerelli/Peare/releases/download/ci-latest/peare-windows-x64.zip"><img alt="Latest Windows CI build" src="https://img.shields.io/badge/Latest_CI-Windows-527fa2?style=for-the-badge"></a>
  <a href="https://github.com/RaulMerelli/Peare/releases/download/ci-latest/peare-linux-x64.tar.gz"><img alt="Latest Linux CI build" src="https://img.shields.io/badge/Latest_CI-Linux-4b7d52?style=for-the-badge"></a>
  <a href="https://github.com/RaulMerelli/Peare/releases/download/ci-latest/peare-android-arm64.apk"><img alt="Latest Android CI build" src="https://img.shields.io/badge/Latest_CI-Android-3c8b52?style=for-the-badge"></a>
</p>

Peare browses archives, packages, executable resources, file systems, and disk
images in one window. It opens nested containers without mounting disk images.
The Opener, Decoder, and Writer libraries also expose public C interfaces.

## Browse, inspect, and edit

- Browse local folders or containers in Tree and Details views, with filters
  and navigation history. Selecting a file shows metadata, not its full preview.
- Open nested archives and disk images on demand. Extract an original member
  without opening its contents first.
- Preview text, images, fonts, executable resources, and every decoded ICO image.
  Image controls include zoom, pan, and image selection.
- Find files by name or content, including supported nested containers.
- Extract files and folders with per-file conflict choices, progress, and cancellation.
- Create supported archives and disk images. Add files and folders, create
  entries, rename, replace, and delete through the same GUI.

Writer targets include 7z, ZIP, TAR, WIM, supported file systems, and disk images.
The [format matrix](docs/SUPPORTED_FORMATS.md) defines supported variants and limits.
The [GUI guide](docs/user/GUI.md) describes commands, safety checks, and cancellation.

> **Development status:** Peare is under active development. Format and sample
> coverage vary. Do not use Peare alone for forensic work, data recovery, or
> integrity checks. See the [project scope](docs/about/PROJECT_SCOPE.md).

## Supported formats

The [format matrix](docs/SUPPORTED_FORMATS.md) lists supported variants and
marks read and write support as `Yes` or `No`. The matrix does not claim that
every variant is production-ready.

## Use Peare from an AI chat

Download the ready-to-run Peare MCP package for your client. It includes the
server, Peare libraries, and their runtime.

| Client | Download |
| --- | --- |
| Claude Desktop on Windows x64 | [Installable extension (.mcpb)](https://github.com/RaulMerelli/Peare/releases/download/ci-latest/peare-mcp-windows-x64.mcpb) |
| Codex or Claude Code on Windows x64 | [Windows ZIP](https://github.com/RaulMerelli/Peare/releases/download/ci-latest/peare-mcp-windows-x64.zip) |
| Codex or Claude Code on Linux x64 | [Linux archive](https://github.com/RaulMerelli/Peare/releases/download/ci-latest/peare-mcp-linux-x64.tar.gz) |

Install it once with the [client setup instructions](docs/agents/AI_AGENT_USAGE.md).
Then open a chat and ask for a file operation in plain language.

> Open `C:\VMs\guest.vmdk`. Delete `leggimi.txt` from the default Windows
> user's Desktop and give me the updated disk.

Peare can find the entry, select its volume, and return a verified copy.
The available operations depend on the file format and variant.

## Build and use

- [Build instructions](docs/development/BUILDING.md)
- [Run Peare](docs/user/RUNNING.md)
- [GUI guide](docs/user/GUI.md)
- [AI agent use](docs/agents/AI_AGENT_USAGE.md)
- [Test guide](docs/testing/TESTING.md)
- [Platform status](docs/platform/PORTABILITY.md)

## Technical documentation

- [C ABI references](docs/ABI/README.md)
- [Architecture](docs/architecture/ARCHITECTURE.md)
- [Developer guide](docs/development/DEVELOPMENT.md)
- [Add an Opener module](docs/development/ADDING_OPENER.md)
- [Add a Writer format](docs/development/ADDING_WRITER.md)
- [Resource compatibility](docs/formats/RESOURCE_COMPATIBILITY.md)
- [Raw payload decoding](docs/formats/RAW_PAYLOAD.md)
- [NTFS reader](docs/formats/NTFS.md)
- [Desired targets](docs/NEXT_TARGETS.md)
- [Project origin](docs/about/ORIGIN.md)
- [Roadmap](docs/about/ROADMAP.md)

## License and notices

Peare uses the GNU Affero General Public License, version 3. See [LICENSE](LICENSE),
[copyright and trademark notices](COPYRIGHT.md), and [third-party notices](THIRDPARTY.md).
