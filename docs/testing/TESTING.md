# Testing

Run commands from the repository root. Test output belongs under `Peare\tmp`;
do not use the operating system temporary directory for project test data.

Peare tests call the built shared libraries through their public C ABIs. The
tests do not use private C++ interfaces.

## Sample Rules

Read [`tests/POLICY.md`](../../tests/POLICY.md) before adding a sample.
Record each sample source and creation method in the fixture README or test
metadata. Keep sample files outside the repository unless redistribution is
permitted.

Use an unchanged real file or a file created by an independent program. Do not
write test code that builds a format sample from bytes or format rules. Do not
mutate, truncate, or corrupt a sample to create another input. A test may create
payload files for a Writer operation. A Writer output may be tested as output,
but an independent program must verify it. A Peare Writer output is not Opener
sample evidence.

## Test Modules

`tests/test_qed_abi.py` checks QEMU-generated QED disks, sparse and zero
clusters, local backing chains, partitions, nested detection and missing backing
files through the public Opener ABI. See [QED fixtures](../../tests/formats/qed/README.md).

`tests/test_bochs_abi.py` checks independently generated Bochs sparse, growing,
and redolog images, including backing chains and positioned reads. See
[Bochs fixtures](../../tests/formats/bochs/README.md).

`tests/test_symbian_sis_abi.py` opens authentic legacy EPOC packages and
independent modern SIS/SISX fixtures through the public Opener ABI. It checks
the exact member paths, sizes, resource types, payload hashes, and detection
after renaming the package to remove its suffix. Fixture provenance is in
`tests/formats/symbian-sis/fixtures/README.md`.

Interactive extraction cases check every conflict choice, apply-to-all and mixed
decisions in Tree and Details. They check cancellation from either dialog,
Enter/Escape keys, metadata, GUI-thread execution, destination-change rejection,
source protection, original payload hashes and unchanged source archives.
Single-file cases run at 100% and 150% scaling. Test dialogs stay offscreen.

Executable-list icon tests compare actual Tree and Details pixels with images
decoded from authentic executable resources through the public ABIs.
Local folders, independent ZIP/7z archives, view changes and F5 check routing
and cache reuse. Selection must remain metadata-only; input hashes must match.
Repeated local refreshes check pending icon rows in the source root and a child
folder. The queue must contain only live, distinct rows after each refresh.
Windows cases use the tracked PE fixture. OS/2 cases require the existing
`PEARE_GUI_OS2_ICON_SOURCE` module and skip separately when it is unavailable.

| Test module | Coverage |
|---|---|
| `tests/check_test_inputs.py` | Blocks test execution when fixtures are absent from the Git index. Checks manifest sources and golden fixture pairs. The local gate runs this check before cache reuse. |
| `tests/test_test_inputs.py` | Checks missing inputs, ignored inputs, exact source names, and golden fixture pairs for the input gate. |
| `tests/test_gui_preview_capture.py` | Uses an independent ZIP to replay real ICO selection, zoom, pane changes, and six-image PNG export offscreen. Rejects clipped font-map captures, invalid image indices, malformed action JSON, and unsafe screenshot paths. Source bytes remain unchanged. |
| `tests/test_gui_selection.py` | Checks Tree/Details selection, shared actions, deferred previews, extraction policies, result filters, cancellation, destination validation, and destination history offscreen. Extraction cases check worker execution and GUI event-loop activity without browser expansion. Native FAT extraction checks all original files against fixed independent hashes. Nested-source ancestry, encrypted headers, source-file protection, and external source replacement have separate cases. Callback faults check staged writes, empty files, and validation before commit. Closed directory sessions check visible errors instead of empty success. Local loading cases check real workers, event-loop activity, bounded row batches, cancellation, source/mode changes, retry, and disposal of workers and progress dialogs. Preloaded folders also exercise cancellable Details publication. |
| `tests/test_gui_navigation.py` | Checks navigation and history menus at 100% and 150% scaling. Includes source hashes, source-open counts, and bounded-history stress. Keyboard cases establish and assert Qt window activation and focus. Real key events check Backspace, Ctrl+L, Ctrl+F, field-isolated Ctrl+A, F3, Alt+F7, Alt+E, and the Edit menu mnemonic. Extraction dialogs are rejected without writing files. Alt+E also runs with the toolbar hidden. F3 must show actual text and reopen the hidden preview pane. Failure artifacts retain the stage, focus, selection, address, and keyboard results. Optional encrypted samples use independent 7-Zip. |
| `tests/test_gui_selection.py::test_archive_listing_slices_and_stale_results` | Uses independent 7-Zip archives, directly and nested, to check batched Tree/Details publication, cancellation, source and mode changes, Retry, source hashes, and deferred icon updates. The independent samples require a local 7-Zip executable. |
| `tests/test_gui_local_preview.py` | Checks metadata-only local selection and explicit F3 previews for PNG, ICO, GIF, font, text, and archive inputs. Checks folder context and original hashes. |
| `tests/test_gui_selection.py::test_selection_summary_has_one_heading` | Checks local, archived, nested, and multiple selections in Tree and Details at 100% and 150% scaling. Checks type summaries, deferred previews, original hashes, and no full-payload requests. A single empty directory in an independent 7z also checks that automatic font detection does not read directory payloads. |
| `tests/test_gui_selection.py::test_archive_open_does_not_probe_file_payloads` | Uses independent 7-Zip outputs in 7z, ZIP, and TAR formats. Checks one-file and two-file archives in Tree and Details, explicit text/image/font previews, and source hashes. The counter measures GUI full-payload requests, not Opener detection reads or operating-system I/O. Separate cases check oversized entries and native font-resource selection. |
| `tests/test_gui_selection.py::test_source_open_worker_lifecycle` | Holds publication after each real source-open or Writer probe operation. Checks GUI events, actual workers at normal interactive priority, Cancel, source/view changes, discarded results, Retry, disabled write actions, source hashes, and worker/dialog disposal. Each case repeats in one window. The barrier tests ownership and publication, not opening speed or interruption of an active ABI call. Encrypted-source cases check password rejection and retry through the GUI. |
| `tests/test_gui_selection.py::test_nested_open_worker_lifecycle` | Uses independent one-level and two-level 7z archives. Checks repeated Cancel, source/view changes, failed collapsed-node Retry, worker disposal, deferred selection, and explicit F3 text after independent parent disposal. Separate cases change only the timestamp of a disposable archive copy before publication and check rejection. Encrypted cases use different parent and child passwords. All samples retain their original bytes. |
| `tests/test_gui_search.py` | Checks name/content search, masks, encodings, chunk boundaries, cancellation, closure, scopes, result navigation, and source hashes. Uses tracked 7z, FAT, and PE samples. Optional local 7-Zip cases check nested detection and encrypted sources. |
| `tests/test_gui_creation.py` | Opens the real creation command offscreen. Compares every format, variant, and filesystem selector with the public Writer ABI. Checks retained destinations, compound suffixes, source protection, input removal, entry names, cancellation before writing, worker priority, GUI events, failure cleanup, and output payloads. Checks password confirmation, masking, unsupported format changes, and encrypted creation with retained credentials at 100% and 150% scaling. Persistent CUD cases check worker execution, icon-timer suspension, GUI events, and progress cleanup. Failed rename, replacement, and creation preserve the disposable archive bytes. Reports never contain passwords. ZIP output is checked with Python's independent reader. Local 7-Zip can check encrypted output. |
| `tests/test_writer_creation_security.py` | Checks the public security catalogue for every creation variant. Unsupported password requests must leave new and existing destinations unchanged, including batch disk creation and legacy ZIP creation. Checks encrypted names and payloads for every 7z creation variant through the public ABI. Local 7-Zip additionally extracts each output when external oracles are enabled. These outputs are Writer evidence, not independent Opener samples. |
| `tests/test_writer_empty_creation.py` | Checks empty-output capabilities, all advertised empty-creation variants and filesystem choices, invalid requests, unchanged destinations on failure, and encrypted empty 7z creation. Checks full CUD after empty TAR creation for each codec variant and filename alias. Checks every empty Debian and RPM variant through CUD, deletion of all files, and another addition. Debian control members must remain unchanged. Compressed zero-filled streams without TAR hints must not become archives. A persistent GUI sequence opens every created output and records memory. Independent readers include Python ZIP/TAR/RPM/digest and codec checks, local 7-Zip or bsdtar, Windows VHDX metadata queries without mounting, and optional Sleuth Kit filesystem identification and root enumeration. These checks do not replace a full allocation audit. |
| `tests/test_empty_tar_abi.py` | Creates empty TAR input with independent bsdtar. Checks file and callback sources, nested ZIP resources, read errors, the required filename hint, addition, and deletion back to an empty archive. The original sample remains unchanged. |
| `tests/test_writer_rpm_creation.py` | Checks native RPM directory creation, empty directories, mixed file/directory inputs, file modes, sizes, digests, and all six codecs. Runs subsequent addition, directory rename, replacement, empty-file creation, and recursive deletion. Checks conflicting paths without changing an existing destination. Independent header/CPIO and codec readers verify output; local bsdtar additionally extracts the CPIO and checks directory types and original file bytes. |
| `tests/test_writer_folder_batch.py` | Checks recursive directory inputs through the public batch ABI, empty folders, unchanged source bytes, flat-format rejection, conflicting paths, links, source changes, enumeration errors, and cancellation rollback at all three phases. Checks folder creation, addition, local-selection inputs, directory drops, and actual Cancel controls offscreen. The persistent Tree/Details sequences create and update the default variant of each directory-capable format; they do not cover every variant or filesystem choice. ZIP/TAR/DEB/RPM have independent payload checks. Local 7-Zip additionally checks supported outputs. Optional Sleuth Kit checks RAW/VHD/VMDK directories and extracted bytes. Windows checks VHDX container metadata without mounting; its inner payload check uses Opener. Memory samples do not prove the absence of leaks. |
| `tests/test_gui_image_preview.py` | Checks fit, zoom, pan, metadata tabs, ICO image selection, and converted export through the GUI. A persistent archive/image workflow checks bounded widget and scene counts. It does not prove absence of all memory leaks. |
| `tests/test_gui_startup_icons.py` | Checks background loading from a real Windows executable and shared identifiers. An optional authentic OS/2 module checks `RT_POINTER` loading. Checks platform file icons, resource-cache reuse, and configured overrides. Separately checks 21 branded assets, ten command icons, and the original association artwork. Pixel checks cover the Add menu area at 100% and 150% scaling. Search uses the dedicated Find icon. |
| `tests/test_source_files_abi.py` | Checks physical source paths, multipart inputs, invalid outputs, callback names, and nested ownership through the public ABI. GUI tests reject creation, extraction, and converted export over open source parts. Local converted-export cases check source aliases and allowed destinations in Tree and Details. Optional authentic TIB/TIBX cases include external deduplication data. |
| Windows junction cases in `tests/test_gui_selection.py`, `tests/test_gui_archive_test.py`, and `tests/test_source_files_abi.py` | Create disposable directory junctions with the Windows `mklink /J` command. Check selected-folder extraction, recursive export roots, and converted output without elevated privileges. Sentinel files remain unchanged. Junction checks do not replace file symbolic-link tests. |
| `tests/test_gui_archive_test.py` | Checks archive testing and recursive resource export in independent worker sessions. Export cases check unchanged browser trees and previews, pending and visited nested scopes, Tree/Details paths, conflicts, empty folders, cancellation, depth limits, and output links. Compiler-built PE inputs check resource hierarchy and payload hashes against the public ABI, directly and inside TAR. Authentic FreeDOS inputs retain explicit errors for DOS MZ payloads without a nested parser. Independent TAR inputs check payloads; optional 7-Zip samples check encrypted headers and credential errors. |
| `tests/test_writer.py::test_empty_independent_7z_gui_complete_cud` | Runs complete GUI CUD on disposable copies of the independent zero-header 7z fixture in Tree and Details. Checks original hashes, update capabilities, paths, and payloads. Local 7-Zip additionally tests each result and extracts the replaced payload when external tools are enabled. |
| `tests/test_nested_pe_memory_abi.py` | Opens a real PE file through the public callback-source ABI and checks that no temporary payload file appears. |
| `tests/test_xbe_resources_abi.py` | Checks XBE section discovery and embedded XPR0 descriptor/data-span extraction through the public Opener ABI. The independent converter reopens and decodes the extracted one-texture XPR0. Multi-resource XPR0 remains without fixture coverage. |
| `tests/test_peare_mcp.py` | Exercises the MCP transport and the public ABIs. Checks folder navigation, payload extraction, split WIM reading, and staged Writer updates. Set `PEARE_MCP_EXE` to test an unpacked release binary. CI supplies the Decoder library path and runs Qt image/font decoding with the offscreen platform. |
| `tests/test_formats.py` | Opens each eligible repository fixture through the Opener ABI and compares its resource tree with a reviewed JSON manifest. Optional QEMU tests cover empty and non-empty stream-optimized VMDKs; the non-empty test compares the complete virtual-disk bytes with the raw source. |
| `tests/test_ntfs_early_abi.py` | Optional local-only NTFS 1.0/1.1/1.2 samples: checks `$VOLUME_INFORMATION` and root enumeration through the public Opener C ABI; 1.1/1.2 also check child enumeration and file reads. Set the corresponding `PEARE_NTFS_EARLY_V1_*_SAMPLE` variables to raw volume paths. The images are not committed; cases skip when unset. |
| `tests/test_tib_abi.py` and `tests/test_tibx_abi.py` | Exercise authentic local TIB/TIBX samples through the Opener ABI. The 9.0.2273 and 9.0.3677 file-level TIB regressions check five paths, sizes, and extracted-byte hashes. The Acronis 15 retention test checks selected payloads in all three chain points and the consolidated archive against source hashes. Set `PEARE_ACRONIS_SAMPLES` to the external sample directory; samples remain outside Git. The TI9 hashes pin Peare's first extraction and are not compared with original guest files. |
| `tests/test_font_samples_abi.py` | Sends standalone font bytes and raw container-resource payloads to Decoder, checks collection faces, scans configured font directories, and tests GZIP/ZIP-wrapped fonts. Opener is tested only for generic container extraction and for not classifying standalone fonts. |
| `tests/test_resource_export_abi.py` | Verifies multi-image `RT_GROUP_ICON` export as ICO through Decoder's C ABI using a real PE fixture. |
| `tests/test_pfm_samples_abi.py` | Checks real PFM metric files through Decoder text and metadata ABI calls. |
| `tests/test_zip_implode_abi.py` | Compares all members of a real Implode ZIP with 7-Zip through the Opener ABI. |
| `tests/test_zipx_methods_abi.py` | Checks Deflate64, BZip2, LZMA, XZ, Zstandard, PPMd restart/freeze/cut-off, MP3, JPEG, WavPack, and all six ZIP DCL Implode modes through the Opener ABI against source files. Optional external samples use the `PEARE_ZIPX_*` variables below. |
| `tests/test_ihex_samples_abi.py` | Compares Intel HEX data records at low and extended addresses with their source payload through the Opener ABI. |
| `tests/test_elf_firmware_abi.py` | Checks ARM ELF32 and AArch64 ELF64 headers, program headers, and load-segment bytes through the public Opener ABI; also tests content detection without an `.elf` suffix. Set `PEARE_ELF64_ARM_LOCAL_SAMPLE` to check the proprietary ELF64/`e_machine=40` sample. |
| `tests/test_gzip_multi_member_abi.py` | Checks concatenated GZIP members through the Opener ABI against both source payloads. |
| `tests/test_tar_compressed_variants_abi.py` | Compares `.tgz`, `.tbz`, and `.tbz2` payloads with their TAR source, opens each nested TAR, and checks a `.taz` alias of an upstream `.tar.Z` sample. |
| `tests/test_wad_decode_abi.py` | Opens and decodes sprites and textures from the external Doom IWAD archive when available. |
| `tests/test_unreal_pak_abi.py` | Checks fixture-backed PAK indices v0-v12, Store/Gzip/Zlib/LZ4/Zstandard, encrypted v9/v11, wrong-key rejection, multi-block payload hashes, content detection without a `.pak` suffix, nested ZIP dispatch, and UE 5.8.2 v12 UTF-8 paths through the public Opener ABI. v13 flat-index coverage is synthetic only. See [fixture provenance](SAMPLE_PROVENANCE.md#unreal-pak-reader-samples). |
| `tests/test_ace_abi.py` | Compares every ACE fixture member path, size, and payload SHA-256 with an independent extraction manifest through the public Opener ABI; checks content detection without an `.ace` suffix. An optional local CP437-name sample can be enabled with `PEARE_ACE_CP437_SAMPLE`. |
| `tests/test_upx_abi.py` | Opens official UPX 5.0.2 PE fixtures through the public Opener ABI. Checks NRV2B/2D/2E and LZMA, filtered and unfiltered streams, restored PE sections, imports, relocations, exports, VERSIONINFO payloads, and rejection of UPX classification for an ordinary PE. Source programs and hashes are in `tests/formats/upx/fixtures/README.md`. |
| `tests/test_isz_abi.py` | Checks UltraISO ISZ v1 ISO 9660 and UDF payloads, all chunk methods, AES-128/192/256, missing/wrong password rejection, split-set payloads and naming, and missing-part rejection against source hashes through the public Opener ABI; checks content detection without an `.isz` suffix. |
| `tests/test_daa_abi.py` | Checks DAA 1.0 payload extraction, content detection without a `.daa` suffix, password rejection and extraction, split-volume reconstruction, and missing-volume rejection through the public Opener ABI. Fixtures and provenance are in `tests/formats/daa/fixtures/README.md` and `SAMPLE_PROVENANCE.md`. |
| `tests/test_erofs_abi.py` | Checks EROFS payload hashes, compressed and chunked layouts, fragments, metadata boxes, nested images and external devices through the public Opener ABI. See [fixture notes](../../tests/formats/erofs/fixtures/README.md). |
| `tests/test_f2fs_abi.py` | Checks F2FS inline, indexed, sparse, linked and LZ4-compressed payloads and encrypted names through the public Opener ABI. See [fixture notes](../../tests/formats/f2fs/samples/README.md). |
| `tests/test_7z_sfx_abi.py` | Checks content-based detection, optional SFX configuration, payload extraction, and nested SFX opening through the public Opener ABI. |
| `tests/test_arj_sfx_abi.py` | Checks ARJ SFX detection without an `.exe` suffix, payload extraction, and nested ZIP dispatch through the public Opener ABI. |
| `tests/test_amiga_adf_abi.py` | Checks OFS and FFS directory trees, file payloads, unusual names, and a GZIP-compressed ADZ sample through the Opener ABI and GUI. Set `PEARE_AMIGA_ADF_DIR` to the local sample directory. |
| `tests/test_android_apk_abi.py` | Checks APK entries, v2/v3/v3.1 signatures and content digests, key-rotation lineage, RSA/ECDSA variants, tamper rejection, and Android binary XML previews through the public ABI and GUI. Optional F-Droid samples use `PEARE_ANDROID_SAMPLE` and `PEARE_ANDROID_V31_SAMPLE`. |
| `tests/test_wim_swm_abi.py` | Opens both parts of a split WIM set and checks every payload hash through the Opener ABI. `tests/formats/wim/gui-preview-cases.json` checks the same parts in the GUI. |
| `tests/test_sims3pack_abi.py` | Checks authentic Sims3Pack member names and byte ranges through the public Opener ABI against the XML manifest. Set `PEARE_SIMS3PACK_SAMPLE` to a locally held sample; no game content is committed. |
| `tests/test_uue_samples_abi.py` | Compares upstream libarchive classic UUencode samples with their `.Z` payloads and checks the RFC 6873 Base64 envelope through the Opener ABI. |
| `tests/test_writer.py::test_uuencode_writer_roundtrip_all_headers` | Checks all four UUencode headers with Python, the Opener ABI, and an offscreen GUI preview. |
| `tests/test_writer.py::test_ihex_writer_variants_with_7zip` | Checks Intel HEX checksums and payloads with Python and the Opener ABI. It checks low-address output with 7-Zip and the GUI. |
| `tests/test_chm_samples_abi.py` | Compares CHM members with independent 7-Zip extractions through the Opener ABI. Set `PEARE_CHM_ITSF2_SAMPLE` and `PEARE_CHM_ITSF2_ORACLE` to enable the optional ITSF v2 sample case. |
| `tests/test_lzip_samples_abi.py` | Opens GNU Lzip test samples through the Opener ABI and compares the decoded payload with the upstream source file. |
| `tests/test_szdd_variant_b_abi.py` | Opens the local Windows 3.1 build 026 SZDD mode B corpus through the Opener ABI and checks declared sizes and selected DOS signatures. Set `PEARE_SZDD_B_SAMPLE_ROOT` to the extracted sample directory. |
| `tests/test_kwaj_samples_abi.py` | Checks KWAJ methods 0–4 through the Opener ABI against libmspack output. It covers 549 authentic method 3 files, 311 Word 6 method 4 files, 111 multi-block MS-ZIP files, and independent method 0–2 samples. |
| `tests/test_xbcompress_samples_abi.py` | Compares Microsoft XBCOMPRESS LZMS, multi-block LZMS, and multi-block MSZIP samples with their original inputs through the Opener ABI. |
| `tests/test_lzma_samples_abi.py` | Opens an LZMA-alone stream from an independent XZ Utils encoder through the Opener ABI and compares its payload with the source file. |
| `tests/test_zstd_samples_abi.py` | Opens independently encoded Zstandard frames through the Opener ABI; checks checksums, empty and concatenated frames, and nested TAR dispatch. |
| `tests/test_lha_samples_abi.py` | Opens configured LHA samples through the Opener ABI and compares names and payloads with 7-Zip. |
| `tests/test_7z_methods_abi.py` | Compares 7z codecs, filters, headers, six compression levels, coder properties, and solid-block settings through the Opener ABI with 7-Zip 19.00. Set `PEARE_7Z_REAL_SAMPLE_ROOT` to compare an external solid archive corpus with 7-Zip. |
| `tests/test_rar4_samples_abi.py` | Compares RAR4 members with 7-Zip output. Covers methods, solid archives, filters, encryption, split volumes, and a compressed Unicode filename. |
| `tests/test_rar5_samples_abi.py` | Compares RAR5 methods, solid streams, filters, encrypted data and headers, and split volumes with 7-Zip through the Opener ABI. It also reads an archive with recovery data. |
| `tests/test_cab_samples_abi.py` | Compares uncompressed, MSZIP, LZX15, LZX21, and Quantum CAB members with 7-Zip through the Opener ABI. Set `PEARE_CAB_SAMPLE_ROOT` and `PEARE_CAB_QUANTUM_SAMPLE_ROOT` to run the external sample cases. |
| `tests/test_rar7_sample_abi.py` | Checks RAR7 algorithm version 1 through the Opener ABI against a real 6 GiB dictionary sample and its output CRC. |
| `tests/test_arj_samples_abi.py` | Compares ARJ methods 0-4, legacy encryption, GOST40, GOST256, GOST256L, and split-volume payloads with independent ARJ extractions through the Opener ABI. |
| `tests/test_xar_samples_abi.py` | Checks XAR corpus samples with stored, zlib, and bzip2 members through the Opener ABI. |
| `tests/test_xar_writer.py` | Checks XAR Store, zlib, and BZIP2 output with Python, the Opener ABI, 7-Zip, and offscreen GUI previews. |
| `tests/test_iso_writer.py` | Checks ISO 9660 Joliet descriptors, path tables, Unicode names, file data, the Opener ABI, 7-Zip, and offscreen GUI previews. |
| `tests/test_deb_samples_abi.py` | Opens official Debian binary packages through the Opener ABI and checks nested control and data TAR members. Set `PEARE_DEB_SAMPLE_ROOT` to the local sample directory. |
| `tests/test_rpm_samples_abi.py` | Opens RPM packages from ArcaOS, Red Hat EL3, and Fedora 42 through the Opener ABI and checks CPIO members. Set `PEARE_RPM_SAMPLE_ROOT` to the local sample directory. |
| `tests/test_writer.py` | Runs CUD operations on disposable disk-image and package copies. Checks GZIP, BZIP2, Unix compress, LZMA-alone, Lzip, XZ, and Zstandard with independent decoders. Checks all ten Lzip levels against Python's raw LZMA decoder, member CRC and size fields, the Opener ABI, the offscreen GUI preview, and WinRAR when installed. Checks all 18 RAR4, RAR5, and RAR7 writer variants with complete ABI CUD and persistent GUI Tree/Details CUD; WinRAR validates outputs when installed. Checks GNU and BSD `ar` creation from zero and complete CUD in persistent GUI Tree/Details runs, with GNU `ar` validating member names and payloads. Checks V7 and USTAR creation from zero and complete CUD in persistent GUI Tree/Details runs, with a system `tar`, Python `tarfile`, and Peare Opener validating outputs. Checks TAR.GZ creation and full CUD through persistent GUI Tree and Details views; TAR.Z creation for all 16 LZW profiles and CUD on an upstream libarchive sample against 7-Zip and the Opener; TAR.XZ creation with all four check types and CUD on an independent XZ sample through the ABI and GUI Tree and Details views; TAR.LZMA at all nine levels and CUD on an XZ Utils sample through the ABI and GUI Tree and Details views. Checks TAR.ZST creation and updates with `python-zstandard`. Checks all 24 Debian control/data TAR compression combinations and existing-package CUD. Checks all six RPM payload codecs and existing-package CUD on real EL3 and Fedora 42 packages. Both package tests check ABI and GUI Tree/Details operations, the Opener, and 7-Zip. Checks WIM Store, XPRESS, and LZX creation and CUD through the ABI and persistent offscreen GUI. Checks updates to 7-Zip and wimlib images, multi-image preservation, named streams, integrity tables, and payloads with 7-Zip and wimlib. Checks supported VMDK output with VMware when configured. Set `PEARE_ZSTD_TEST_EXECUTABLE` to a Zstandard CLI path when 7-Zip is older than 24.01. |
| `tests/test_android_package.py` | Checks the ELF architecture of native libraries in a built Android APK. It does not run the APK on a device. |
| `tests/test_cpp11_gate.py` | Checks compiler arguments, target coverage, and include paths for the native Windows GCC gate. Native compiler probes accept C++11 and reject default lambda arguments. |
| `tests/test_local_gate.py` | Checks receipt guards with isolated Git responses. Rejects unstaged files, untracked files, index changes, and Git failures. Does not change the repository index. |
| `tests/test_gate_contract.py` | Checks the real PowerShell gate functions. Rejects unbounded Linux builds, native `-j` overrides, duplicate commands, and changed CI runtime paths. Checks relative local runtime paths and workflow validation before receipt reuse. |
| `tests/test_gate_cache.py` | Checks cache invalidation, failed evidence, complete test coverage, and native Windows TAR selection. Distinguishes absolute and relative runtime paths. Reuses unchanged native results across gate-control changes, but rejects changed sources, tools, or evidence. |
| `tests/check_cpp11.py` | Checks all first-party C++ translation units from the Windows Ninja compile database. Uses native Windows GCC with strict C++11 syntax checks. The local pre-commit gate runs this check. |
| `tests/run_tests.py` | Runs pytest and stores pytest files and Python bytecode in `tmp/test-output`. Linux CI uses four xdist workers; Windows CI and the Windows local gate use two to avoid timeouts in concurrent offscreen GUI writer scenarios. |
| `tests/run_gui_preview_tests.py` | Runs offscreen GUI previews for arbitrary source files and full resource-tree paths. |
| `tests/run_gui_writer_tests.py` | Runs a manifest-driven CUD scenario through the GUI on a disposable image copy. It holds the test process briefly before and after the scenario so the external monitor can capture baseline and final memory samples, including on fast CI runners. |

The writer tests require `pytest`, `pytest-xdist==3.8.0`, and `zstandard` from
PyPI. Linux CI uses four xdist workers; Windows CI and the local gate use two
because concurrent offscreen GUI writer scenarios time out at higher parallelism.
The Zstandard package acts as an independent decoder for Zstandard Writer output.

The repository golden tests use fixtures under `tests/formats`. Each fixture
must include its source and redistribution terms. Samples with unknown origins
are not independent evidence.

Listing regressions close a real ABI session before different enumeration calls.
They check unavailable and partial listings, retained entries, error details, and recovery in Tree and Details.
They do not modify sample bytes or replace ABI status values.
The independent `empty.7z` fixture checks successful zero-entry listings through file and callback-source ABIs.
The same fixture checks the GUI without requiring an external tool in CI.
An unrecognized empty file checks inline opening errors without a modal message box.
Interactive extraction, resource export, and archive tests assert normal worker priority.

Local listing cases move disposable directories after the GUI lists them.
They check missing folders, replacement by a file, empty folders, retained types, disabled creation commands, and recovery through Retry or Refresh.
No sample bytes or host permissions are changed.
Refresh cases check Tree and Details selections, expanded branches, history, filters, scroll positions, and newly created local entries.
Optional independent encrypted 7z cases check credential reuse during Refresh.
Refresh diagnostics count root and Details insertion batches.
Local rows are inserted as one batch, and source restoration does not build an intermediate Details view.
These checks detect per-row model insertion without depending on machine-specific timing limits.

## Run Tests

Build Peare with the repository build script. Then run:

```powershell
py tests/run_tests.py -q
```

The runner stores pytest files, temporary files, and Python bytecode in
`tmp/test-output`. This path is ignored by Git.

The GUI Writer runner writes its copied image, report, and screenshot to
`tmp/test-output/gui-writer` by default. The GUI preview runner uses
`tmp/test-output/gui-previews`.

## Process Crash Recovery

These optional tests use disposable copies of real disk images. Each test
starts a separate Writer process and writes a payload. The NTFS VMDK, VHDX,
and FAT16 VHD tests terminate the process after the rollback journal is durable
and the image has changed. Recovery runs through the Writer ABI and restores
the full image hash. The FAT16 dynamic VHD test also checks the original file
size. The split VMDK test uses a nine-extent disk derived from the Lumia VHDX.
It tests FAT and NTFS. For each file system, it terminates the process during
extent staging and after one extent is published but before descriptor replacement.
It checks both file-system trees, then runs another update to remove each orphan.
QEMU checks the updated descriptor and all nine extents.
The VMDK version 2 test converts the real CHR disk with QEMU's `zeroed_grain`
option. It terminates Writer during monolithic sparse updates to both Ext2 and
Ext3, then requires recovery to restore the complete image hash.
The exFAT crash test uses the 64 MiB image created by `fsutil` and `exfatprogs`.
It converts the image to monolithic sparse VMDK version 2 and writes 32 MiB so
the test can observe and interrupt the commit. Recovery must restore the full
image hash.

Set the local samples and enable the tests:

```powershell
$env:PEARE_RUN_PROCESS_CRASH_TEST = '1'
$env:PEARE_NTFS_CRASH_TEST_IMAGE = '<path-to-local-ntfs-vmdk-sample>'
$env:PEARE_VHDX_CRASH_TEST_IMAGE = '<path-to-local-vhdx-sample>'
$env:PEARE_FAT_CRASH_TEST_IMAGE = '<path-to-local-fat-vhd-sample>'
$env:PEARE_EXT_DISK_TEST_IMAGE = '<path-to-local-ext-disk-sample>'
$testOutput = Join-Path (Get-Location) 'tmp\test-output'
New-Item -ItemType Directory -Force -Path $testOutput | Out-Null
$env:PEARE_EXFAT_TEST_IMAGE = Join-Path $testOutput 'exfat-64MiB-clean.img'
$env:PEARE_QEMU_IMG = (Get-Command qemu-img -ErrorAction Stop).Source
$splitDir = Join-Path $testOutput ("split-crash-" + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $splitDir | Out-Null
$env:PEARE_SPLIT_VMDK_CRASH_TEST_IMAGE = Join-Path $splitDir 'lumia-split.vmdk'
& $env:PEARE_QEMU_IMG convert -p -f vhdx -O vmdk -o subformat=twoGbMaxExtentSparse $env:PEARE_VHDX_CRASH_TEST_IMAGE $env:PEARE_SPLIT_VMDK_CRASH_TEST_IMAGE
py tests/run_tests.py -q tests/test_writer.py::test_ntfs_vmdk_process_termination_recovers_disposable_copy
py tests/run_tests.py -q tests/test_writer.py::test_ntfs_vhdx_process_termination_recovers_disposable_copy
py tests/run_tests.py -q tests/test_writer.py::test_fat_vhd_process_termination_recovers_disposable_copy
py tests/run_tests.py -q tests/test_writer.py::test_split_vmdk_process_termination_cleans_unpublished_files
py tests/run_tests.py -q tests/test_writer.py::test_vmdk_v2_process_termination_recovers_disposable_copy
py tests/run_tests.py -q tests/test_writer.py::test_exfat_vmdk_v2_process_termination_recovers_disposable_copy
```

## Offscreen GUI Previews

Use one format-independent path for every GUI preview. A case gives a source
file or folder and the exact path shown in Peare's navigation tree. The path can
cross any number of nested containers, but it must select a leaf. The runner
saves one screenshot per case and fails if Peare cannot navigate to the path,
render preview content, or save a valid PNG.

On Windows, the build script stores the offscreen plugin in
`build-windows/test-plugins/platforms`. The GUI runners use this path by
default. Set `QT_QPA_PLATFORM_PLUGIN_PATH` to override it.

For a large sample set, pass a JSON manifest. Each case needs `name`, `source`,
and `tree_path`. Set `min_images` when the case must render a known number of
preview images. Use `sample_id` to group several resources from one source file.
Set `--jobs` to run cases in parallel and `--report` to save all results.

Manifest cases must include `expected_size` and `expected_sha256`. The runner
compares them with the selected payload. It also checks that the selected item
is a leaf and that loaded GUI paths have no duplicates. A zero-byte leaf can
have no preview text. Ad hoc `--case` runs can omit the ABI oracle. Their report
sets `oracle_verified` to `false`.

```powershell
py tests/run_gui_preview_tests.py `
  --exe build-windows/Release/Peare.exe `
  --case siemens-fwf "C:/samples/mobile.zip" "Mobile2ndGen/17.0/Images/KTP_4_Mobile/KTP_4_Mobile_V17_0.fwf" `
  --case standalone-font "C:/samples/font.ttf" "" `
  --case dll-font "C:/samples/fonts.dll" ".rsrc/RT_FONT/#1001/#1033"
```

The runner does not infer a format or choose a resource. Tests must provide the
same full tree path that a user can select in the GUI. A manifest can include a
`password` value for encrypted samples. Standalone font files go directly to
Decoder. Opener is used only when the source is a container; it returns the
selected record bytes without interpreting them. A complete font grid requires
one displayed cell per glyph. A blank glyph is valid and does not need visible
pixels.

The complete Opener fixture manifest is `tests/gui/opener-preview-cases.json`.
It covers every input fixture in `tests/formats/*/fixtures` and every hashable
GUI leaf. It also checks the empty-output and RAR4 Unicode cases. Intel HEX
address markers are not GUI files, so the manifest omits them. Run it after a
Windows build:

```powershell
py tests/run_gui_preview_tests.py `
  --exe build-windows/Release/Peare.exe `
  --manifest tests/gui/opener-preview-cases.json `
  --output-dir tmp/test-output/gui-previews/opener `
  --report tmp/test-output/gui-previews/opener-report.json `
  --jobs 2
```

## Archive Directory Tests

`test_archive_directory_entries_abi.py` creates small archives with 7-Zip and
WinRAR. It checks exact directory paths and file hashes through the Opener ABI.
It also checks that explicit archive directories are not lazy containers.
The test covers 7z, RAR4, and RAR5. Run it with:

```powershell
py tests/run_tests.py -q tests/test_archive_directory_entries_abi.py
```

## Offscreen GUI Writer Tests

The GUI Writer runner accepts a JSON scenario with generic create-directory,
create-file, add-files, rename, replace, and delete operations. It invokes the
GUI actions, supplies answers to their dialogs, and checks each expected path.
The test executable must be built with `tools/build/build_windows.bat`. The runner copies
the input image before it starts and verifies that the original sample hash
does not change. For descriptor-based VMDK files, it also copies every listed
extent. The GUI scenario runs with `QT_QPA_PLATFORM=offscreen`.

The FAT16 GUI test runs every CUD operation in both Tree and Details views. It
uses the local Lumia EFIESP sample from `PEARE_FAT16_TEST_IMAGE`, checks that
the current Details location stays open after each update, then reopens the
copy through the Opener C ABI and checks original and changed payload hashes.
The DOS mTCP test uses `PEARE_VMDK_TEST_IMAGE` to run the same scenario on a
real monolithicSparse VMDK and its FAT16 partition.

The CHR 7.20.6 test runs the same scenario on its real Ext2 and Ext3
partitions. The Lumia VHDX test selects its first NTFS target through the
Writer ABI and checks the matching partition in the GUI. The Ext4 depth-3 and
exFAT tests use their real local samples. Each test runs in Tree and Details
views and checks the reopened file hashes.

The Ext4 extent ABI tests use external e2fsprogs 1.47.4 and Sleuth Kit 4.14.0.
They cover initialized, sparse, and unwritten extents at depths 0-5 on
disposable copies, plus depth promotion through fragmentation on the CHR 7.20.7
Ext4 partition. Set `PEARE_EXT_DISK_TEST_IMAGE` to a local sample path, then run:

```powershell
py tests/run_tests.py -q tests/test_writer.py -k 'ext4_extent_tree_depths_replace_on_disposable_copy or chr_7207_ext4_splits_and_collapses_multilevel_extent_tree'
```

```powershell
$testOutput = Join-Path (Get-Location) 'tmp\test-output'
New-Item -ItemType Directory -Force -Path $testOutput | Out-Null
$env:PEARE_FAT16_TEST_IMAGE = '<path-to-disposable-fat16-sample-copy>'
$env:PEARE_FAT_DOS_TEST_IMAGE = '<path-to-local-dos-floppy-sample>'
$env:PEARE_VMDK_TEST_IMAGE = '<path-to-local-vmdk-sample>'
$env:PEARE_EXT_DISK_TEST_IMAGE = '<path-to-local-ext-disk-sample>'
$env:PEARE_VHDX_TEST_IMAGE = '<path-to-local-vhdx-sample>'
$env:PEARE_EXT4_DEPTH3_TEST_IMAGE = '<path-to-disposable-ext4-depth3-sample-copy>'
$env:PEARE_EXFAT_TEST_IMAGE = Join-Path $testOutput 'exfat-64MiB-clean.img'
$env:PEARE_CHR_7_20_7_LARGE_TEST_IMAGE = '<path-to-disposable-chr-large-sample-copy>'
$env:PEARE_GUI_EXE = 'build-windows/Release/Peare.exe'
py tests/run_tests.py -q tests/test_writer.py -k gui_cud_offscreen
```

The test configuration searches the standard `build-windows` output folders.
Set these variables to select explicit library paths:

```powershell
$env:PEARE_OPENER_LIB = 'build-windows/Release/PeareOpener.dll'
$env:PEARE_DECODER_LIB = 'build-windows/Release/PeareDecoder.dll'
$env:PEARE_WRITER_LIB = 'build-windows/Release/PeareWriter.dll'
```

When pytest-xdist is enabled, `tests/run_tests.py` uses `loadgroup` scheduling.
The 2 GiB ReFS compressed fixture, VHD/VHDX GUI CUD cases, and persistent GUI
empty-creation matrix share the `high-memory` group, so those full-coverage
cases run sequentially instead of competing for memory. Other test groups
remain parallel.

Tests that require a library skip when that library is unavailable. Local sample
tests skip unless their documented environment variables point to existing
files. They write only to temporary copies; they do not change the original
sample.

`test_formats.py` accepts `PEARE_UPDATE_EXPECTED=1` to rewrite golden manifests.
Use this only for an independently sourced fixture. Review the tree and verify
payload hashes with an independent tool before accepting the new manifest.

## Current Font Results

The font ABI suite was run against the current built libraries on 2026-10-31.
It reported 274 passed and 13 skipped. Standalone files were sent
directly to Decoder. Container tests used Opener only to obtain raw resource
bytes. The test code defines the font variants and optional sample inputs.

## Optional Sample Variables

| Variable | Sample |
|---|---|
| `PEARE_DOOM_IWADS_ZIP` | Path to an external Doom IWAD ZIP archive. |
| `PEARE_ACRONIS_SAMPLES` | External Acronis TIB/TIBX sample directory used by the Opener ABI tests. |
| `PEARE_GUI_OS2_ICON_SOURCE` | Authentic OS/2 executable or DLL with a decodable `RT_POINTER` resource numbered 1. |
| `PEARE_RAR4_SAMPLE_ROOT` | External RAR4 and RAR5 samples for the Opener ABI tests. |
| `PEARE_RAR5_RECOVERY_SAMPLE` | External RAR5 archive with an inline recovery record. |
| `PEARE_RAR5_RECOVERY_EXPECTED` | Original payload stored in the RAR5 recovery sample. |
| `PEARE_CAB_SAMPLE_ROOT` | External uncompressed, MSZIP, and LZX15 CAB samples for the Opener ABI tests. |
| `PEARE_CAB_QUANTUM_SAMPLE_ROOT` | External CAB samples for Quantum windows 10 to 21, mixed compression methods, and history across blocks. |
| `PEARE_RAR7_SAMPLE` | External RAR7 algorithm version 1 sample for the Opener ABI test. |
| `PEARE_RAR7_VERIFY_FULL` | Set to `1` to decode the full 4.56 GB RAR7 sample and check its output CRC. This test needs several GiB of RAM. |
| `PEARE_LZIP_SAMPLE_ROOT` | Path to the GNU Lzip source `testsuite` directory. |
| `PEARE_LZIP_MULTI_MEMBER_SAMPLE` | Lzip file created by an independent encoder from `test.txt` and `README.md`. |
| `PEARE_LZIP_EMPTY_SAMPLE` | Empty Lzip member created by an independent encoder. |
| `PEARE_LZIP_TAR_SAMPLE` | Lzip file created by an independent encoder from the repository TAR fixture. |
| `PEARE_UUE_RFC_SAMPLE` | External RFC 6873 UUencode Base64 sample with introductory and trailing text. |
| `PEARE_UUE_RFC_PAYLOAD` | Expected payload decoded from the RFC Base64 vector by Python's standard decoder. |
| `PEARE_ZIPX_EXTERNAL_SAMPLE` | Optional multi-member PPMd ZIPX archive with reviewed payload hashes. |
| `PEARE_ZIPX_PPMD_SAMPLE` | Optional 7-Zip PPMd ZIPX sample created from the project README. |
| `PEARE_ZIPX_WAVPACK_SAMPLE` | External ZIPX archive with WavPack-compressed WAV members. |
| `PEARE_ZIPX_WAVPACK_ORACLE_DIR` | Original WAV members for the WavPack ZIPX comparison. |
| `PEARE_ZIPX_MP3_SAMPLE` | WinZip ZIPX archive that uses method 94. |
| `PEARE_ZIPX_MP3_SOURCE` | Original MP3 source used for the method 94 comparison. |
| `PEARE_ZIPX_JPEG_SAMPLE` | WinZip ZIPX archive that uses method 96. |
| `PEARE_ZIPX_JPEG_SOURCE_DIR` | Original JPEG source directory for the method 96 comparison. |
| `PEARE_ZSTD_ERROR_SAMPLE_ROOT` | Optional upstream Zstandard decompression-error corpus for malformed-stream rejection. |
| `PEARE_ZSTD_UPSTREAM_SAMPLE_ROOT` | Optional upstream Zstandard golden-decompression samples. |
| `PEARE_ZSTD_CLI` | Official Zstandard CLI used to provide expected output for upstream samples. |
| `PEARE_ARJ_SAMPLE_ROOT` | Local ARJ archives used by the Opener ABI test. |
| `PEARE_ARJ_ORACLE_ROOT` | Independent 7-Zip extractions used as the expected ARJ output. |
| `PEARE_ARJ_EDGE_SAMPLE_ROOT` | External ARJ32 legacy-encrypted sample root. |
| `PEARE_ARJ_ENCRYPTED_SAMPLE` | Optional external ARJ32 encrypted sample. |
| `PEARE_ARJ_ENCRYPTED_ORACLE` | ARJ32 extraction of the encrypted sample. |
| `PEARE_ARJ_GOST40_SAMPLE` | Optional external ARJ32 GOST40-encrypted sample. |
| `PEARE_ARJ_GOST40_ORACLE` | ARJ32 extraction of the GOST40 sample. |
| `PEARE_ARJ_GOST256_SAMPLE` | ARJ version 2 archive encrypted with GOST256. |
| `PEARE_ARJ_GOST256_PASSWORD` | Password for the ARJ version 2 sample. |
| `PEARE_ARJ_GOST256_ORACLE` | ARJ extraction of the GOST256 sample. |
| `PEARE_ARJ_GOST256L_SAMPLE` | ARJ version 3 archive encrypted with GOST256L. |
| `PEARE_ARJ_GOST256L_PASSWORD` | Password for the ARJ version 3 sample. |
| `PEARE_ARJ_GOST256L_ORACLE` | ARJ extraction of the GOST256L sample. |
| `PEARE_ARJ_GOST256L64_SAMPLE` | ARJ version 3 sample with a 64-byte password. |
| `PEARE_ARJ_GOST256L64_PASSWORD` | 64-byte password for the GOST256L sample. |
| `PEARE_ARJ_GOST256L64_ORACLE` | ARJ extraction of the 64-byte-password sample. |
| `PEARE_ARJ_SPLIT_SAMPLE` | External multi-volume ARJ archive used by the split-member ABI test. |
| `PEARE_ARJ_SPLIT_ORACLE` | ARJ extraction of the complete split-member sample. |
| `PEARE_FONT_SAMPLE_ROOTS` | Optional list of font directories, separated by the platform path separator. |
| `PEARE_NTFS_TEST_IMAGE` | Disposable copy source for an NTFS image. |
| `PEARE_VMDK_STREAM_TEST_IMAGE` | Stream-optimized VMDK sample. |
| `PEARE_UNSAFE_VMDK_TEST_IMAGE` | Split VMDK with divergent redundant grain-table entries; read-only Writer target probe only. |
| `PEARE_VMDK_TEST_IMAGE` | Monolithic sparse VMDK sample. |
| `PEARE_VMDK_SPLIT_TEST_IMAGE` | Split VMDK descriptor; its extents are copied with it. |
| `PEARE_VHD_DYNAMIC_TEST_IMAGE` | Dynamic VHD sample. |
| `PEARE_VHDX_TEST_IMAGE` | Lumia VHDX sample. |
| `PEARE_NTFS_GUI_TEST_IMAGE` | NTFS volume or disk image for GUI CUD tests. |
| `PEARE_EXT_DISK_TEST_IMAGE` | Real MikroTik CHR disk with Ext2 and Ext3 partitions. |
| `PEARE_EXT2_GUI_TEST_IMAGE` | Ext2 volume image for GUI CUD tests. |
| `PEARE_EXT3_GUI_TEST_IMAGE` | Ext3 volume image for GUI CUD tests. |
| `PEARE_EXT4_DEPTH3_TEST_IMAGE` | e2fsprogs Ext4 image with a three-level unwritten-extent tree. |
| `PEARE_EXFAT_TEST_IMAGE` | 64 MiB exFAT sample formatted by `exfatprogs`. |
| `PEARE_QEMU_IMG` | QEMU executable; used to create disposable container variants. |
| `PEARE_FAT16_TEST_IMAGE` | FAT16 image sample. |
| `PEARE_FAT_DOS_TEST_IMAGE` | DOS FAT image sample. |
| `PEARE_FAT_FLOPPY_CUD_IMAGES` | Semicolon-separated floppy image paths. |
| `PEARE_DSK_TEST_IMAGES` | Semicolon-separated OS/2 DSK image paths. |
| `PEARE_VMWARE_VDISKMANAGER` | VMware `vmware-vdiskmanager.exe` path for independent VMDK checks. |

The Lzip sample corpus comes from the [GNU Lzip 1.26 source release](https://download-mirror.savannah.gnu.org/releases/lzip/).
GNU Lzip 1.11 created the local multi-member sample from `test.txt` and `README.md`.
It also created the empty-member sample from an empty input. These samples are not committed.

The DOS FAT12 test uses Peare rollback-journal state fixtures next to a
disposable copy. It checks legacy and checksummed recovery, then rejects
malformed or corrupted journals without changing the image. These fixtures are
not filesystem samples.

Disk Copy 4.2 ABI tests use independently generated CiderPress II images.
They compare the exposed data and tags and open nested ProDOS volumes. See the
[fixture record](../../tests/formats/dc42/fixtures/README.md) for limitations.

DART ABI tests compare decoded data and tags with hashes of the independent
source disk. See the [fixture record](../../tests/formats/dart/fixtures/README.md).

## 2IMG Tests

`tests/test_twoimg_abi.py` checks original sections, nested filesystem
extraction and independent sector hashes for CiderPress II 2IMG fixtures.
See the [fixture notes](../../tests/formats/twoimg/fixtures/README.md).

## Apple Pascal Tests

`tests/test_apple_pascal_abi.py` checks block and DOS sector order, directory
entries crossing block boundaries, positioned reads, and nested opening against
CiderPress II output and project-owned payloads. See the
[fixture notes](../../tests/formats/apple_pascal/fixtures/README.md).

## Classic HFS Tests

The public Opener ABI reads CiderPress II HFS fixtures with nested directories,
Mac Roman names, separate forks, multi-node catalogs and overflow extents.
Tests compare payloads with the original inputs and exercise positioned reads,
ZIP nesting and the Disk Copy 4.2 wrapper. See [HFS fixtures](../../tests/formats/apple_hfs/fixtures/README.md).

## Apple II CP/M Tests

`tests/test_apple_cpm_abi.py` checks DOS and ProDOS sector order, the 800 KiB
allocation layout, and multi-extent file reads against independent CiderPress II
output. See the [fixture notes](../../tests/formats/apple_cpm/fixtures/README.md).

## Macintosh MFS Tests

`tests/test_apple_mfs_abi.py` checks flat directories, Mac Roman names, fork
payloads, fragmented allocation chains, nested ZIP access and corrupt chains
through the public ABI. See the [fixture notes](../../tests/formats/apple_mfs/fixtures/README.md).

## Amiga RDB Tests

`tests/test_amiga_rdb_abi.py` checks RDB partitions, OFS/FFS payloads, hard and
soft links, larger blocks, standalone volumes and nested access through the public
ABI. See the [fixture notes](../../tests/formats/amiga_rdb/fixtures/README.md).

`tests/test_amiga_sfs_abi.py` checks SFS0 and SFS2 directory trees and exact
payload bytes, including nested and empty files, through the public ABI. Both
fixtures are detected without relying on a filename extension. See the
[fixture notes](../../tests/formats/amiga_sfs/fixtures/README.md).

**VDI GUI memory regression**

The VDI GUI CUD matrix runs all 64 variant, filesystem, and view combinations
in one offscreen process. Each case uses a disposable image and checks the
result through the Opener ABI. The test records retained memory after each
case and enforces a growth budget after warm-up; it does not prove that the
GUI has no leaks. The memory report includes the disposable copy size and
duration, GUI scenario duration, and total elapsed time for each case.

On Windows, updates to fixed VDI images can stage changed ranges in a sparse
overlay and publish them with the existing rollback journal. Full staging
remains available if the overlay cannot be opened, and dynamic VDI keeps its
full staging path.

VDI Writer capability queries use the content signature to reach the disk
target scanner directly. The scanner still validates the VDI and its volumes;
the signature alone does not make an image writable. The ABI matrix checks
the target count, supported operations, and rejection of an invalid index.

The ReFS ABI tests expand the original compressed disk into a disposable
sparse file. They retain the full logical geometry and all nonzero blocks,
and verify the original tree and payload hashes.
