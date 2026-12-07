# ZPAQ Reader

## Scope

Implement a native ZPAQ level 1/2 reader from Matt Mahoney's public v2.06
specification. Original reader and writer sources may be read, built, traced,
and used as behavioral references and comparison oracles. Do not copy or
integrate their code, and do not add a runtime dependency. Independent tools
may verify fixtures and output. Keep ZPAQ parsing and decoding in its own
Opener module.

## Source cross-check

Use the original ZPAQ sources as behavioral references alongside the public
specification. The source is not copied into Peare and is not a runtime
dependency. Compare matching paths, then preserve each finding with an ABI
test:

| Original ZPAQ path | Peare path | Evidence |
| --- | --- | --- |
| `Decompresser::findBlock()` locates block markers and validates level/header. | Archive scan, locator validation, and `parseBlockHeader()`. | Level 1/2, embedded archive, and malformed-header ABI tests. |
| `Decompresser::findFilename()`, `readComment()`, and `readSegmentEnd()` parse segment framing and integrity markers. | Segment loop, model-free/modeled decoders, and `PostProcessor`. | Streaming, SFX, SHA-1, and multi-segment ABI fixtures. |
| `Decompresser::decompress()` initializes entropy state at the first segment of a block. | `coderState` is retained across segments in that block. | Exact Calgary extraction against the official 7.15 executable. |
| The v2.06 grammar gives model-free lengths as little-endian positive integers and shows ECD ending at segment EOS; its section 4 decoder instead returns EOS on a zero-length block. Official `unzpaq206.cpp` and `libzpaq` 5.00/7.15 use big-endian counts plus a zero-length block; the 7.15 writer emits four-byte counts and uses 64 KiB chunks. | `decodeModelFreeSegment()` accepts both byte orders and both observed/grammar-shaped endings, then streams chunks through POST. | Official-writer samples cover 65,535-, 65,536-, and 65,537-byte payloads and an ambiguous payload that would fool a premature little-endian parse. The official Calgary journal has five Level 2 blocks with zero model components, and all 14 extracted files match the original ZPAQ 7.15 output. No independent little-endian archive fixture is available. |
| `Jidac::read_archive()` interprets C/D/H/I blocks, fragment references, and incomplete transactions. | `parseJournal()` validates records, resolves fragment slices, and stops at an incomplete C transaction. | Authentic fragile, deduplicated, deletion/history, multi-index, interrupted-update, and Calgary journal ABI fixtures. |
| `Jidac::read_archive()` also tracks revisions in legacy streaming archives; `-version N` selects a prior state. | Named stream segments start version records, while unnamed segments append to the current file version. | Official 6.00 TINY/SOLID archives: `-version 1` extraction hashes match the historical payloads exposed by Peare's public ABI. |
| `Jidac::read_archive()` recognizes JIDAC blocks only when the 28-byte name shape and ` jDC\x01` comment marker both match. | `isJournalSegment()` checks the complete journal signature before routing a segment to journal parsing. | An official 6.00 streaming file named like a D block remains a file; official extraction and Peare's public ABI return identical payloads. |
| The 6.00 `Jidac::add()` TINY path omits the locator and segment checksum. | Direct `zPQ` block start and checksum-optional segment handling. | Multi-block archive with repeated names, generated and extracted by the official 6.00 distribution; exact payloads through Peare's public ABI. |
| The 6.00 `Jidac::add()` SOLID path writes a locator, segment comments, and checksums for consecutive files in one block. | Locator scan and repeated segment decoding with block-level model state. | Multi-block archive with repeated names, generated and extracted by the official 6.00 distribution; exact payloads through Peare's public ABI. |
| In legacy streaming modes, each named segment starts a file; later unnamed segments continue it. A repeated filename in a later block replaces the prior file on extraction. | `streamingFiles` clears accumulated slices on a named segment and appends unnamed continuation segments. | Official 6.00 TINY and SOLID archives with repeated names; the 6.00 extractor and Peare both return the latest exact payload. |
| The 6.00 `Jidac::add()` journal path emits C/D/H/I transaction blocks for added and replaced files. | `parseJournal()` validates records, resolves fragment slices, and exposes retained file history. | Two-update archive generated and extracted by the official 6.00 distribution; current and historical payloads verified through Peare's public ABI. |
| Original `libzpaq.cpp::ZPAQL::execute()` defines opcode operand widths and register, memory, assignment, ALU, hash, and branch behavior. Original `zpaq.cpp::Jidac::add()` accepts custom ZPAQL configurations. | `ZpaqModule.cpp` implements the HCOMP/PCOMP virtual machines. | Direct source comparison confirms the original interpreter sign-extends branch operands relative to the next opcode; Peare increments past the operand then sign-extends the same signed-byte range. Official 6.00 and 7.15 writers generated opcode-family, branch-outcome, and control-flow fixtures from project-owned input. The public-ABI checks include both outcomes of `if`, `ifnot`, `ifl`, and `ifnotl`, relative/long jumps, a loop, and the maximum positive short offset `JF +127`. The minimum negative short offset `-128` has no official-writer fixture: the 7.15 assembler emits a long backward jump at that boundary. Original sources are references only and are not integrated. |
| `Predictor::predict0()` and `Predictor::update0()` define MIX's masked context, signed weighted sum, gradient scaling, rounding, and weight clamp. | `ZpaqModel::predict()` and `ZpaqModel::update()` implement those operations with explicit signed-division helpers and bounded weights. | Adaptive MIX/MIX2 ABI fixtures generated by the official writer pass; Calgary provides an additional real-archive check of combined models. The source is a behavioral reference, not included in Peare. |

### Reference snapshots

- Official [libzpaq 5.00 source archive](https://mattmahoney.net/dc/libzpaq500.zip), SHA-256 `7EEE5DB3BEFEC5E2F16E00F6D3977C34C75F8CC9A67C4DCA61D4E4D8A85A6409`.
  `Encoder::compress()` writes stored lengths most-significant byte first;
  `Decoder::loadbuf()` and `Decoder::skip()` read them the same way.
- Official standalone [unzpaq 2.06 reference decoder](https://mattmahoney.net/dc/unzpaq206.cpp), SHA-256 `F4B807A5F1F388CFDEDABC3F61BCD549D0E387D6DF4D5BF4A6CF3354C5936FC0`.
  Its model-free branch assembles lengths with `curr = curr << 8 | byte`.
- Official [libzpaq 7.15 source](https://github.com/zpaq/zpaq/blob/master/libzpaq.cpp).
  Its `Encoder::compress()`, `Decoder::decompress()`, and `Decoder::skip()` also
  use big-endian model-free lengths. These sources were inspected as references
  only; none is included in Peare or its runtime dependencies.
- Oracle search: [zpaq-go](https://pkg.go.dev/github.com/morsuning/zpaq-go)
  describes itself as a port of `libzpaq`; [omnizip-zpaq](https://docs.rs/omnizip-zpaq/latest/omnizip_zpaq/)
  wraps its codec in a private 11-byte container. Neither is an independent
  standard ZPAQ archive writer for the PDF-defined little-endian path.

When a source/specification difference appears, test the original executable or
an independently produced archive where possible; do not silently assume either
description is authoritative for compatibility.

## Required coverage

- Streaming archives and level 1/2 entropy streams.
- ZPAQL header validation, HCOMP/PCOMP virtual machines, all specified model
  components, and arithmetic decoding.
- Legacy streaming file revisions and journal C/D/H/I blocks, fragment
  deduplication, versions, deletions, and rollback-visible versions.
- SHA-1 integrity checks, AES-256-CTR/Scrypt encrypted archives, and multipart
  archives.
- ABI-level tests with independent-tool fixtures and malformed-input cases.

## Current status

As of 2026-12-07, Peare has a native C++11 ZPAQ reader integrated through the
public Opener ABI. The implementation covers Level 1/2 streams, ZPAQL models
and postprocessing, legacy stream and journal history, deduplication, integrity
checks, Scrypt/AES-256-CTR encryption, multipart input, and TINY/SOLID modes.
It has no ZPAQ source code or runtime dependency.

The official Windows build passed with `tools/build/build_windows.bat`. The
focused public-ABI selection passed 66 tests, with 43 deselected. It includes
official ZPAQ 6.00 TINY, SOLID, and journal samples including old stream
revisions, plus a jDC-lookalike filename regression; 7.15 adaptive-MIX,
multipart, encryption, rollback, and malformed-input tests. The full Calgary
archive was checked separately against the official extractor, with all 14
payloads matching byte-for-byte; that corpus stays outside the repository. A
scan of its official block tags found five Level 2 blocks with zero model
components, so the Calgary comparison also exercises real model-free blocks.
Original reader and writer sources have been inspected and used as behavioral
references and comparison oracles, not copied into Peare.

No current test failure is known. The v2.06 document has an internal model-free
framing discrepancy: its section 2 grammar gives little-endian positive chunk
lengths and places segment EOS after ECD, while section 4 says a zero-length
block produces EOS. The official `unzpaq206.cpp` decoder and `libzpaq` 5.00/7.15
use big-endian lengths and a zero-length block before the separate segment EOS.
Peare accepts both byte orders and both endings after validating complete
framing. Official-writer fixtures exercise big-endian framing; no independent
little-endian archive fixture exists, so that byte order lacks end-to-end
evidence. Rollback tests cover every partial locator/signature byte and several
D-block offsets, but not every D-block byte. Branch tests now include the
maximum positive short offset (`JF +127`). The original 7.15 assembler emits a
long backward jump at the short-offset minimum (`-128`), so no fixture covers
that encoding; source comparison confirms the interpreter's signed-byte rule.
Not every operand combination is covered. Opcode families are exercised by a
writer-generated HCOMP configuration; branch tests exercise both outcomes of
all four conditional forms and a loop. These are coverage limits, not recorded
reader failures.

## Historical work log

Entries below preserve the result as it was recorded on that date. A dated
failure may have been fixed later; use the current status above and the
source-to-evidence inventory below for present-day status. Re-run a case before
reporting a historical failure as current.

- **Not complete:** on 2026-12-06, Peare opened the complete local official
  ZPAQ 7.15 Calgary archive through the public ABI. All 14 file names, sizes,
  and SHA-256 hashes matched extraction by the official ZPAQ 7.15 executable;
  total decoded size was 3,141,622 bytes. This crosses the 1 MiB output-store
  threshold and verifies the temporary-file spool path. The archive is
  `%TEMP%\Peare-zpaq-calgarytest2.zpaq` and remains outside Git because corpus
  redistribution terms are unresolved. Calgary covers core-model decoding,
  block transitions, repeated file fragments, and the large HCOMP flush path;
  it does not establish support for every required feature or variant.
- Rechecked on 2026-12-06 against the current `PeareOpener.dll`: opened that
  same local Calgary archive through the test C-ABI binding and compared all
  14 payloads byte-for-byte with the official extraction under
  `%TEMP%\Peare-zpaq-calgary-oracle`. Result: 14/14 exact matches.
- 2026-12-06: differential tracing against the original ZPAQ 7.15 decoder
  found that arithmetic low/high state persists across segments in a block:
  `libzpaq` initializes the decoder at the first segment only. This differs
  from the v2.06 prose, which says to initialize it at every segment. Peare
  follows the original decoder behavior; exact Calgary payload comparison
  validates that choice. Reference tracing also showed valid HCOMP EOF flushes
  can take 23,065,483
  instructions, exceeding the previous limit; the bounded limit is now 32 Mi
  instructions, with a distinct error for limit exhaustion versus invalid
  program bounds. No original source was copied into Peare. The latest
  Windows C++11 build completed; the focused ZPAQ ABI selection passed 58
  tests, 43 deselected. The suite includes six archives made by the official
  writer with standard methods 0 through 5; Peare returns both tracked source
  files byte-for-byte from each. A multipart journal made as two physical
  parts also preserves and returns both revisions through callback sources.
  The suite also includes an SFX generated with the
  published zpsfx 1.01 stub and an official ZPAQD 7.15 streaming archive;
  both the stub and Peare ABI return the exact `alpha.txt` bytes. This is not
  full conformance: the little-endian model-free path has no independent
  archive fixture, and rollback combinations are not exhaustive. Streaming
  output now uses a shared `IByteStore`: it stays in memory up to 1 MiB, then
  spills to an auto-removed `QTemporaryFile`; resources reference segment
  slices lazily. Calgary verifies the spool path. Journal payloads and
  reconstructed journal files now use lazy `IByteStore` slices and
  concatenations. A 3,141,858-byte D-block payload across 57 fragments was
  generated by the official ZPAQ 7.15 writer from Calgary; the official
  `-test` and Peare public-ABI path, size, SHA-256, and payload comparisons
  passed for all 14 files. The archive and corpus remain under `%TEMP%` and
  are not committed. The original `zpaq.cpp` writer confirms the D layout:
  fragment data, LE32 fragment sizes, optional first-fragment ID, then count;
  the matching H record carries compressed block size and each SHA-1/size.
  Peare checks that layout against the original `unzpaq206.cpp` reader's
  validation rules without copying either implementation. Entropy-encoded
  segments are now bounded-read views over the archive store; the arithmetic
  decoder does not copy them into a `QByteArray` or impose the former 256 MiB
  segment-input cap.
  `open(path)`, file detection, and `openParts` now parse through
  `QFileByteStore`/`ConcatStore`; the cursor keeps a 64 KiB sequential-read
  cache rather than copying the complete archive. All journal payloads now
  remain in the output store and C/H/I metadata is parsed through positioned
  reads; the old 256 MiB metadata copy limit is removed. Encrypted input uses
  an AES-CTR `IByteStore` that decrypts bounded 64 KiB reads. This follows the
  original `zpaq.cpp::InputArchive::read` offset and the original
  `libzpaq.cpp::AES_CTR::encrypt` counter calculation; the encrypted
  multipart callback test crosses a part boundary. ZPAQL memory is separately
  capped at 256 MiB. Original decoder and writer
  sources are permitted behavioral references and comparison oracles; none
  has been copied into Peare or added as a runtime dependency.
- 2026-12-06: the original ZPAQ 7.15 writer created an encrypted method-1
  archive from the 768,771-byte Calgary `book1` file using `-key`. Its own
  `x -test` passed. Peare opened it through the public ABI with the fixture
  password and returned the exact path, size, and SHA-256, exercising multiple
  decrypt-store reads across 64 KiB boundaries. The validation archive remains
  temporarily at `%TEMP%\Peare-zpaq-encrypted-large-validation.zpaq`; it is not
  a committed fixture.
- Rechecked on 2026-12-06 with `tools/build/build_windows.bat` and
  `py -m pytest -c tests/pytest.ini -p no:cacheprovider -q
  tests/test_zpaq_abi.py tests/test_callback_source_abi.py -k zpaq`:
  build succeeded; 58 passed, 43 deselected. The comparison used the original
  `unzpaq206.cpp` and `libzpaq.cpp` as references only; no third-party source
  was copied into the project. The official v2.06 document explicitly treats
  its reference decoder as part of the specification and permits code to
  resolve document/code discrepancies while preserving compatibility.
- Rechecked on 2026-12-07 with `tools/build/build_windows.bat` and
  `py -m pytest -c tests/pytest.ini -p no:cacheprovider -q
  tests/test_zpaq_abi.py` plus the ZPAQ selection in
  `tests/test_callback_source_abi.py`: Windows C++11 build succeeded; 55 ZPAQ
  ABI tests and 5 callback-source tests passed after adding the historical
  `-tiny` and `-solid` fixtures. The source cross-check map above records which
  original-reader paths are compared with Peare and the evidence used for each.
- Original-reader comparison for journal history: `Jidac::read_archive()`
  tracks revisions separately, and its `-all` mode exposes them by revision
  number. A four-update ZPAQ 7.15 fixture covers three contents for one path,
  deletion, and re-addition of another path. The file timestamps intentionally
  repeat across historical revisions; Peare now adds an ordinal only when two
  historical entries would otherwise receive the same `[version date]` name.
  The ABI test checks all five file-version payloads against the source files.
- Original-decoder comparison for adaptive MIX: `Predictor::update()` in
  `libzpaq.cpp` computes the scaled error with an arithmetic right shift by
  four, then updates each weight with `(error * prediction + 4096) >> 13` and
  clamps it to the signed 20-bit range. Peare's `floorDiv` and `roundDiv`
  reproduce those operations. All 11 adaptive-MIX ABI tests pass, and the
  official Calgary archive's exact payload comparison covers adaptive MIX in
  a large multi-component model. MIX failures recorded in the historical
  section below were resolved; they are not current failures.
- Original-decoder audit: ZPAQ Level 1 requires at least one model component.
  Peare now rejects a Level 1 block with zero components. The public-ABI
  regression test changes only the level byte of the valid model-free fixture;
  the valid Level 1 and Level 2 fixtures continue to pass. This rule is checked
  by `Decompresser::findBlock()` in the original `libzpaq.cpp`; that source is
  a behavioral reference only and is not included in Peare.
- Original-decoder audit: `Compressor::writeTag()` emits a 13-byte locator for
  blocks embedded after an executable prefix, and `Decompresser::findBlock()`
  scans for the next block. Peare now searches for locators both before the
  first block and between concatenated blocks. Public-ABI probes around
  independent ZPAQ 7.15 fixtures returned the exact payloads and SHA-256s;
  generated wrappers are temporary, not committed fixtures.
- Original-model audit: `Predictor::init()` rejects SSE components when
  `start > limit * 4`. Peare now applies the same header constraint; an ABI
  regression mutates the official SSE fixture to violate it and confirms
  rejection, while the unmodified fixture still decodes correctly.
- Original-writer audit: `Jidac::add()` writes the transaction C block with a
  size of `-1` before appending data, then rewrites it with the committed data
  size. `Jidac::read_archive()` treats a negative size as an incomplete update
  and stops at that transaction. Peare recognizes the high bit at the C-block
  boundary, before attempting to decode later partial blocks. An authentic
  ZPAQ 7.15 interrupted-update fixture confirms that the last committed state
  remains readable; broader interruption points remain unverified.

Original ZPAQ 6.47 source audit found the supported `-fragile` journal mode:
D-blocks omit redundant fragment sizes, while H-blocks retain sizes and hashes.
Peare previously rejected its zero-count D trailer. Peare now uses the matching
H-block sizes to slice the D payload, while still checking fragment sizes and
SHA-1. The authentic 6.47 writer fixture extracts to the exact three
project-owned inputs through the public ABI, with three fragments in one
D-block. The original source is a reference only; it is not part of Peare.

### Earlier probes (historical; superseded by the current results above)

- 2026-12-06: the original ZPAQ 7.15 decoder calls ISSE `find()` at `C8=1`,
  while the v2.06 prose says `C8=0`. Peare now follows the original decoder's
  lookup boundary; no source code was copied. Official ZPAQD 7.15 probes for
  both tracked inputs (`alpha.txt` and `beta.txt`) pass with ISSE sizebits
  1, 2, and 3 through Peare's public ABI, with exact payload hashes. The beta
  sizebits-3 vector is retained as `isse-sizebits3-beta-v1.zpaq` and protects
  the correction. At the time of this probe, Calgary still failed; the current
  Calgary result is recorded above.
- 2026-12-06: compared the Calgary block listing and isolated block streams
  with official ZPAQ 7.15. Block 1 (`calgary\bib`) opens through Peare's public
  ABI; isolated block 5 decodes, then is rejected only because it contains no
  readable entries. Both the full archive and an isolated block 6 slice fail
  at output byte 12 in that earlier build; the failure was later fixed as
  recorded above.
  This replaces the older note that the failure was in block 1. No source code
  was copied; the original decoder was consulted as a behavioral reference.
- Earlier `C8=0` traces below document the now-superseded implementation and
  remain only as investigation history; do not treat them as current behavior.
- 2026-12-06: a scratch full decoder written from the same formulas failed the
  known-good sizebits-1/2 controls, even after fixing its own `find()` branch.
  Discard that prototype as invalid evidence; no reader source changed from it.
- 2026-12-06: changing the arithmetic split from the specified `CURR <= MID`
  to `<` did not fix that probe and regressed the public ABI suite (10 passed,
  26 failed). The specified comparison was restored; this trial is rejected.
- 2026-12-06: the native Windows build passes in MSVC C++11 mode and all 37
  ZPAQ public-ABI tests pass without xfail handling. Adaptive MIX now uses the
  reference prediction order: shift each signed weight right by 8, multiply by
  its input prediction, sum, then shift the sum right by 8. The official
  `libzpaq.cpp` was consulted to resolve this behavior; no source was copied or
  added to Peare.
- 2026-12-06: an official ZPAQD 7.15 197-byte sample with `CONST 128 -> ISSE`
  and `sizebits=0` opens through Peare's public ABI and returns the source
  payload exactly. A temporary strict-H0 tie experiment made the same valid
  sample fail after 86 decoded bytes, so it was reverted. The v2.06 erratum
  changes only the H1-versus-H2 comparison; it does not change the H0 minimum
  tie behavior.
- 2026-12-06: an A/B probe found an unresolved ISSE context-start discrepancy.
  Using `C8=1` decodes a ZPAQD 7.15 direct-context Spleen archive exactly but
  makes Calgary fail at output byte 12; using the published `C8=0` pre-lookup
  reaches byte 22,895 in Calgary and then fails. Neither behavior is an
  accepted complete fix, and the temporary Spleen probe was not retained.
- 2026-12-06: Calgary model-prefix probes narrow the remaining failure to an
  ISSE using the full Calgary HCOMP-derived contexts. Officially generated
  prefixes with components 0-4 decode exactly; adding component 5 (`ISSE 19 4`)
  fails. Replacing the earlier components with constants still fails with that
  HCOMP and ISSE, while CM and ICM controls pass. Direct-context ISSE size 19
  and two-ISSE chains decode exactly. This is a reproducible interaction gap,
  not a verified correction; the broader ISSE interoperability gap remains.
- 2026-12-06: the v2.06 literal `P[i]` ISSE weight-update trial did not decode
  a controlled hash-context archive and broke the existing official ISSE ABI
  fixture. A repeat on the new sizebits-3 byte-context probe also failed. The
  interoperable `P[j]` update remains unchanged. A single `hashd`
  context fails with ISSE but passes with CM and ICM; replacing that context by
  the current input byte makes ISSE pass. This narrows the failure to ISSE's
  handling of evolving HCOMP contexts, not the weight-update operand alone.
- 2026-12-06: a bounded trace of the official-tool sizebits-3 byte-context
  Calgary probe locates the first bad decision at source byte 10, C8=5, with
  context 32, row 2, history 0, and a neutral input prediction. The history
  table, pre-update weights, and prediction match a standalone simulation of
  the v2.06 equations through the decision; both predict logit -11. The sample
  requires bit 0, but Peare's arithmetic interval selects 1. This does not prove
  an arithmetic-decoder defect: `CURR <= MID` follows the specification, so the
  mismatch remains between the documented model and the model used to produce
  the valid sample. The temporary logger is removed. The specification's `P[i]`
  first-weight update breaks an existing official fixture and did not fix this
  probe; no formula change is justified by this evidence.
  A separate ZPAQFranz v66.1a binary extracted the same streaming sample and
  produced a SHA-256 identical to the source Calgary `bib`; the failing input
  is therefore not an invalid archive or a single-tool encoder artifact.
- 2026-12-06: a temporary official-tool archive using `ISSE 19 0` with the
  Calgary `bib` HCOMP and `d=1 a=128 hashd` decoded identically with ZPAQ 7.15.
  Peare's output matched the source for 6,350 bytes, then diverged; this
  confirms a reproducible ISSE/hash-context failure, not a bad archive. The
  temporary partial output and error files were removed; no production fix is
  established by this probe.
- 2026-12-06: before the current correction, a C8=1 ISSE lookup trial fixed a
  synthetic `a=128` probe and generated Calgary prefixes but the complete
  Calgary archive still failed at output byte 12 (C8=251, input exhausted).
  The current code now uses C8=1, as the original decoder does. It passes the
  sizebits 0-3 vectors and the sizebits-21 Calgary `bib` probe; the complete
  Calgary failure remains unresolved.
- 2026-12-06: exact Calgary `bib` component-prefix ablation under the baseline
  lookup passes prefixes ending at components 3-5; adding component 5
  (`ISSE 19 4`) is the first failure. Prefixes ending at components 9-15 pass
  because the final ICM predictor does not depend on the failing ISSE chain;
  they do not validate that chain. Prefix 16 fails when MIX first consumes
  those outputs. A repeated C8=1 full-archive run fails at output byte 12, so
  neither lookup rule is a complete fix. Temporary experiment and diagnostic
  code were removed; the production baseline remains unchanged.
- 2026-12-06: replacing component 5 with ICM or CONST keeps the Calgary `bib`
  prefix decodable; keeping it ISSE fails even when its input is changed from
  component 4 to CONST. The first wrong output byte for the size-19 case is
  66,162 (`0x65` instead of source `0x61`); a size-20 ISSE shifts it to 75,026,
  and a size-0 ISSE diverges at byte 161. At the size-19 failing bit, the
  observed `find` chose H0 after three equal-priority initial rows, as the
  specification requires. This rules out a generic sixth-component failure
  and the tested input-link choice, but does not yet identify or fix the ISSE
  context/state mismatch. The 255-state transition table has no invalid
  transitions under an independent enumeration of the published rules.
- 2026-12-06: audited every ZPAQL opcode used by the Calgary `bib` HCOMP
  program against the public opcode table: memory/register operations, HASH,
  HASHD, unsigned arithmetic/comparisons, and relative conditional jumps match
  the interpreter. This narrows, but does not prove, the remaining failure to
  ISSE with evolving contexts rather than the HCOMP instruction semantics.
- 2026-12-06: rechecked the v2.06 `find()` revision note against its displayed
  line. The erratum changes the H1-versus-H2 comparison to strict `<`; the
  implementation already uses that comparison and keeps H0 on a minimum tie.
  A temporary alternative that selected H2 on a three-way tie still failed
  the official Calgary prefix probe and was reverted. It was not a fix.
- 2026-12-06: a standalone check derived only from v2.06 confirms the code's
  complete 255-state bit-history set, all 510 transitions, `find()` branch
  result for all 16,581,375 priority triples, and `hmap4()` for C8 0..255.
  The first attempt at the checker incorrectly added inverses of invalid
  canonical states; the corrected checker matches the published state set
- 2026-12-06: tested the v2.06 `cminit` scale literally as `2^23` instead of
  the interoperable `2^22` table scale. The official Windows C++11 build
  succeeded, but 8 of 35 public-ABI tests failed, including ISSE, MIX, and
  streaming fixtures. Reverting the experiment restored all 35 tests. No
  source change remains from this experiment; the published formula and its
  table scaling need reconciliation before changing initialization.
- 2026-12-06: generated an official-tool Calgary `bib` prefix with only the
  sixth component's ISSE size changed from 19 to 21. ZPAQ 7.15 verified the
  archive and Peare returned all 111,261 bytes with the expected SHA-256. The
  corresponding size-19 and size-20 probes still diverge. This points toward
  size-sensitive context-table behavior, but is diagnostic evidence only and
  does not establish a fix.
- 2026-12-06: compared the first 64 Calgary `bib` HCOMP executions from the
  size-21 archive with ZPAQD 7.15's trace. All six context values matched for
  every byte after accounting for the decoded `PASS` marker. Temporary tracing
  was removed from production code. This rules out an early HCOMP divergence;
  it does not explain the size-19 ISSE failure.
  exactly. This does not validate the data-dependent HCOMP/ISSE interaction.
- ZPAQ path names now use `/`. Absolute drive/root prefixes are removed from
  exposed member names, and parent-directory segments are rejected. The ABI
  suite includes an official-tool journal fixture whose stored name is an
  absolute Windows path.
- Passing these 35 tests is evidence for the covered fixtures, not proof of
  complete compatibility with every ZPAQ archive. Keep the remaining scope and
  unverified cases below explicit.
- The stock method-1 archive `pcomp-stock-method1-v1.zpaq` exercises a
  substantially larger official PCOMP program than the earlier custom probes.
  The official ZPAQ 7.15 extractor and Peare's public ABI both return the
  project-owned payload with SHA-256
  `62A936AABB954DFCC5A6B4DACF15B22D5B00DFFF7DBFBC6D139CF65F025C2481`.
- Specification-only checks on 2026-12-06 rejected two tempting changes:
  applying the MIX prediction's inner floor to each product broke six ABI
  fixtures; using ISSE output `P[i]` instead of its input `P[j]` broke the
  independent ISSE fixture. Both changes were reverted. The Calgary mismatch
  remains unexplained; neither experiment is a fix.
- The v2.06 CM and SSE equations store probabilities at 7-bit scale with a
  22-bit range. Their update clamps now use `(1 << 22) - 1`; the Windows build
  and all 35 ABI tests pass. Long independent 100 KiB CM, MATCH, AVG, and SSE
  probes also round-trip byte-exactly, but the Calgary 46-component block
  still fails. This clamp correction is not the Calgary fix.
- The official Calgary listing identifies the first failing block as a
  22-component model (`calgary\bib`) and another independently failing block
  as a 46-component model (`calgary\geo`). Slicing either block into a
  temporary archive reproduces the failure. The separate Calgary block that
  exercises the PCOMP instruction set opens by itself and validates its
  segment checksum. Thus the current remaining failure is in complex model
  decoding, not the general ZPAQL instruction interpreter. No Calgary corpus
  bytes were added to the repository.

### Detailed historical traces

The notes below record earlier experiments and test results. They are not the
current status; where they conflict, use the dated status above and the source-
to-evidence inventory below.

- The published MIX update equation is textually ambiguous across specification
  revisions. Level 1 v1.00 and Level 2 v2.06 render the ERROR expression with
  unbalanced parentheses; Level 2 v2.01 renders a materially different rate
  placement. The current reader uses the v2.06 interpretation
  `floor((Y * 32767 - squash(P[i])) * rate / 16)`. This matches that revision's
  likely intent, but six valid adaptive-MIX fixtures still fail. Do not describe
  the published parenthesization as unambiguous or claim this interpretation is
  proven interoperable.
- The MIX update computes `ERROR = floor(error * rate / 16)` before the
  rounded weight adjustment, following the likely v2.06 operation order. A
  fresh C++11 build succeeds, but the ABI suite remains 28 passing and six
  adaptive-MIX failures. This equation interpretation does not close adaptive
  MIX.
- The updated MIX error-floor order was rebuilt and rerun through the public
  ABI on 2026-12-06. Result: 28 passed, six adaptive-MIX failures. The
  previously recorded fractional-rate implementation is not the spec order;
  correcting it did not resolve the remaining divergence.
- A separate spec-only Python recurrence tested 36 combinations of the
  documented MIX equations' integer rounding boundaries against
  `mix-one-input-p180-v1.zpaq`. The exact v2.06 equations reproduce `00 5D`
  instead of the known `00 5A`; none of those rounding-boundary variants
  reproduces the source. This narrows the mismatch but does not justify a
  production change.
- A fresh C++ trace after applying the specified error floor matches the
  Python recurrence through the first bad decision: after prefix `01011`,
  MIX emits logit 171 (`p1=30649`), and the arithmetic decoder returns 1 where
  the known source bit is 0. Temporary tracing was removed. The discrepancy
  is inside the format's model/stream behavior, not a C++-only recurrence bug.
- Rechecked on 2026-12-06: the official Windows build targets C++11 and reports
  no pending compilation. `pytest` loads the resulting
  `build-windows/Release/PeareOpener.dll`; the six adaptive-MIX ABI tests still
  fail with `--runxfail`. ZPAQ 7.15 `x -test` and extraction confirm the
  `mix-one-input-p180-v1.zpaq` fixture and payload. This is not a skipped test,
  stale DLL, or bad fixture. The exact MIX cause remains unresolved; do not
  repeat the recorded rate, truncation, or initialization variants.
- A fresh spec-equation simulation of that 99-byte ECD stream decodes the
  leading `PASS` byte and then `0x5D`, matching Peare's wrong output rather than
  the expected `0x5A`. Skipping all MIX updates while decoding the initial
  `PASS` byte changes the output to `0x7F`, so that training interpretation is
  not the fix. The entropy stream and initial end marker are being read; the
  remaining mismatch is the adaptive model state.
- Fresh trace on 2026-12-06 of the minimal `CONST 200 -> MIX(rate 24)` case
  confirms the first divergence after decoded prefix `01011`: the next source
  bit is 0, while the current model selects 1 at logit 214. A trial using
  C++ truncation for the intermediate `error * rate / 16` regressed the known
  passing `CONST 160` case and left the other failures; it was reverted. The
  rebuilt baseline remains 28 passing and six failing public-ABI tests. No
  corrective equation has been established.
- A proposed bit-exact differential between `CONST 180 -> MIX(rate 24)` and
  `CONST 128/232 -> MIX2(rate 12)` is invalid: both encoded streams are 99
  bytes, but their ECD SHA-1 values differ (`54c68521...` vs `9861e13d...`).
  Their matching initial prediction does not make them a decoder oracle.
- A fresh binary-header inspection of `adaptive-mix-one-input-v1.zpaq` confirms
  the encoded components are exactly `CONST 200` followed by
  `MIX(sizebits=0, j=0, m=1, rate=24, mask=0)`. Header parsing is therefore not
  the source of the adaptive MIX failure. The six ABI failures remain open.
- A diagnostic 1.5x MIX learning-rate multiplier was rejected on 2026-12-06:
  it added a failure to the previously passing `CONST 160` adaptive control
  while leaving the other adaptive fixtures failing. Production code remains
  at the published `rate / 16` scaling.
- Earlier notes misread the rendered v2.06 page 11. The outer `floor()` covers
  the rate scaling too: `ERROR = floor((Y * 32767 - squash(P[i])) * rate / 16)`.
  The implementation now follows that order, then applies `round(ERROR *
  P[k] / 8192)`. The clean ABI result remains 28 passing and six adaptive-MIX
  failures, so another cause remains.
- On 2026-12-06, a temporary trace from a fresh Windows build of the minimal
  `CONST 180 -> MIX(rate 24)` ABI fixture confirmed that the decoded `Z` bits
  match through `01011`; at C8=43 the known next bit is 0, but Peare predicts
  logit 171 and decodes 1. The trace showed the one-input MIX input remains
  208 and recorded each pre-update weight and adjustment. It was diagnostic
  only and has been removed. This confirms the current state at the failure;
  it does not identify a valid correction. Adaptive MIX remains unresolved.
- On 2026-12-06, tested two non-spec initial MIX weights against the ABI
  vectors. `floor(65535/m)` caused 14 failures, including fixed-rate controls;
  using 65535 only for `m=1` caused 13 failures, including the one-input
  rate-zero controls. Both experiments were reverted. Initialization remains
  `floor(65536/m)` as specified.
- On 2026-12-06, a temporary `4/3` increase to the MIX learning rate made the
  focused ABI result worse (27 passed, seven failures, including the previously
  passing P=160 vector). It was reverted. The v2.06 rate scaling remains in
  source; this experiment is not a fix.
- On 2026-12-06, checked the ABI test harness after editing `ZpaqModel.cpp`:
  `tests/conftest.py` loads the existing DLL and does not build it. Tests run
  before rebuilding were therefore not evidence for those source edits. A
  fresh `tools/build/build_windows.bat` build followed by the ABI suite reports
  28 passed and six adaptive-MIX failures. A rebuilt early-floor update had the
  same six failures and was reverted; only the post-build result is valid.
- On 2026-12-06, a four-times MIX gradient candidate (denominator `4 * 8192`)
  was built and tested against the one-input adaptive controls. The normal
  adaptive fixture, the P=180 fixture, and the known-good P=160 fixture failed;
  the candidate was reverted. Keep the published `rate / 16` factor.
- On 2026-12-06, a clean rebuild removed stale diagnostic output from the
  loaded DLL; the adaptive-MIX ABI failure remains without that trace. The
  retained `adaptive-mix-one-input-v1.zpaq` fixture uses `CONST 200` (logit
  288), as its header and config show. Older notes reporting logit 208 or 171
  describe a different `CONST 180` probe and must not be applied to this file.
  A v2.01 equation variant was checked against the public ABI and rejected: it
  also changed rate-zero MIX weights and broke fixed-weight controls.
- Follow-up on 2026-12-06: reran the v2.01 expression with an explicit
  `rate == 0` no-op, as required for fixed weights. The rate-zero control then
  passed, but the official adaptive one-input fixture still failed. The
  historical expression does not explain the interoperability defect and is
  not retained in production code.
- The official ZPAQ compression description expresses MIX learning as
  `L * (bit - p) * stretch(input)`, with `L = rate / 2^12` and stretched
  predictions in units of 1/64. Converting that equation to the format
  specification's integer weight units yields the existing `rate / 16`
  factor and `2^13` input divisor. It does not explain the adaptive-MIX
  failures and is not a basis for changing the implementation.
- On 2026-12-05, the existing 65-archive single-input MIX rate sweep was
  checked through the public ABI: rate 0 passes; rates 1 through 64 fail.
  Two proposed arithmetic changes were tested and rejected: flooring the
  rate-scaled error did not change the six known adaptive-MIX failures, and
  symmetric negative tie rounding broke two previously passing fixtures.
  Both changes were reverted. No MIX fix has been established by these tests.
- On 2026-12-05, the generated `squash` and `stretch` tables were checked
  against the published formulas using 100-digit decimal arithmetic. All
  4,096 `squash` and 32,768 `stretch` entries matched the current `double`
  implementation exactly. This rules out LUT rounding as the source of the
  adaptive-MIX mismatch; production code was not changed.
- On 2026-12-05, a clean rebuild forced `ZpaqModule.cpp` to recompile because
  the incremental DLL still contained diagnostic strings absent from the
  source. The rebuilt DLL contains none of those strings. The public-ABI suite
  remains 28 passed and six failed. A temporary trace compiled from current
  sources reproduced the first wrong bit in `adaptive-mix-one-input-v1.zpaq`:
  at C8=43 the expected source bit is 0, but the model supplies probability
  numerator 63301 and the arithmetic decoder returns 1. Before that decision,
  LOW=1362823168, HIGH=2698128300, and CURR=2618173851. The model's input is
  logit 288 and its MIX weight is 48767 after the fifth source bit. This
  confirms the first divergence from a fresh build; it still does not explain
  the model-state mismatch. Temporary trace code has been removed and the
  clean production build has been restored.
- On 2026-12-05, the typeset Level 2 v2.06 equation was visually inspected.
  It floors the rate-scaled error before the rounded weight adjustment. The
  initial implementation retained the fractional rate factor through the
  final adjustment; the 2026-12-06 ABI test of the literal operation order is
  recorded above and did not resolve adaptive MIX.
- On 2026-12-05, the standard ZPAQ 7.15 archiver independently reproduced the
  adaptive MIX failure: `zpaq add -method x4.0c0m0.24` created a valid archive,
  and `zpaq x -test` passed, but Peare's public ABI returned status 6. This
  rules out a ZPAQD-only fixture-generation issue; adaptive MIX decoding is
  still unresolved.
- On 2026-12-05, a fresh ABI trace of `adaptive-mix-one-input-v1.zpaq`
  confirmed that decoding reaches the payload, then diverges at C8=43: the
  known source bit is 0, but the decoder selects 1. It subsequently consumes
  the ECD until the arithmetic stream is exhausted at decoded byte 745. The
  failure is before hash and journal validation; its cause is still unknown.
- The 2026-12-04 build and ABI results describe the same fractional-rate
  implementation. A temporary ZRLE expansion was removed after the minimal
  fixture localized the divergence before any such sequence. No temporary
  debug prints remain in the module.
- A short MIX trace confirms the minimal fixture trains on the eight zero bits
  of the raw PASS marker, then diverges on the sixth bit of `Z`. Its single
  CONST input, zero HCOMP context, and one MIX cell rule out upstream-model and
  cell-selection causes. The trace follows the implemented update equation;
  it does not identify why the official decoder reaches a different decision.
- A native module is integrated through format detection, the Opener factory,
  and the C ABI. It is not complete or ready to claim full ZPAQ support.
- On 2026-12-04, the official ZPAQ v1.00 reference decoder extracted
  `adaptive-mix-one-input-v1.zpaq` after removing only the 13-byte locator
  prefix that predates v1.00. Its extracted `alpha.txt` is byte-identical to
  the project fixture and its embedded SHA-1 passes. This confirms the sample
  is valid for the official decoder; Peare still rejects it through the public
  ABI, so the adaptive MIX failure is a real decoder interoperability defect.
  The executable is a temporary black-box oracle only; no third-party source
  is used or included.
- The official Level 1 Revision 1 (2009) and Level 2 v2.06 (2016)
  specifications publish the same MIX prediction and weight-update equations.
  The failure is not explained by a documented legacy MIX variant; do not add
  a guessed mode or alter the learning rate to fit one fixture.
- Static audit on 2026-12-04 confirms MIX header arguments are parsed and
  consumed in specification order (`sizebits, j, m, rate, mask`). This is not
  the cause of the adaptive MIX failures.
- Re-running the minimal one-input adaptive MIX test with pytest `--runxfail`
  confirms `open_file()` itself returns ABI status 6 (`Unable to open input`);
  the test never reaches tree, path, hash, or payload assertions. The public
  ABI masks the module's internal decode error, so this run does not localize
  the failing decoder stage further.
- A temporary trace on `adaptive-mix-one-input-v1.zpaq` localized the first
  wrong bit to the first source byte: expected `0x5A`, but at C8=43 (after
  prefix `01011`) the decoder selects 1 instead of 0. The interval is
  LOW=1362823168, HIGH=2698128300, CURR=2618173851; the current probability
  numerator is 63301, while the maximum numerator that selects 0 is 61611
  (logits 214 versus at most 176). This proves a MIX probability/state mismatch
  before post-processing or journal parsing; it does not yet identify which
  update is wrong. The temporary trace was removed, and the Windows C++11 build
  passed afterward. The six adaptive MIX failures remain open.
- MIX2 cell selection now applies the component's declared C8 mask. A new
  official ZPAQD 7.15 fixture (`mix2-sizebits1-mask0-v1.zpaq`) exercises a
  two-cell adaptive MIX2 with `mask=0`; the public ABI returns the exact
  project-owned source payload. This fixes a separate multi-cell MIX2 issue;
  it does not resolve adaptive MIX (component 7).
- On 2026-12-04, `tools/build/build_windows.bat` succeeded in MSVC C++11 mode
  after the MIX2 mask correction. The focused public-ABI suite reported 28
  passed, six strict expected failures, and one warning. All six failures are
  still adaptive MIX cases. A temporary mistaken edit to the SSE cell lookup
  was caught by the ABI suite and fully reverted; no SSE change remains.
- A controlled differential in `tmp/zpaq-mix-context-probe/` compares
  official ZPAQD 7.15 MIX and MIX2 archives generated from the same
  project-owned 79-byte source. The adaptive pair is not equivalent after the
  first update: MIX weights are independent and are not constrained to sum to
  65536, while MIX2 maintains complementary weights. Therefore the different
  ECDs and Peare results (MIX rejected, MIX2 read exactly) do not isolate a
  decoder defect or identify its cause. The corresponding rate-zero pair has
  identical 217-byte ECDs (SHA-256
  `421C017330087091E3C4E08F86027A8CAD17DB4284B80E3D500CA7A3F00EFD2B`), and
  both open through Peare's ABI with the exact source payload. This confirms
  the two fixed-prediction controls only.
- The independent two-update journal fixture opens through the public ABI. Its
  latest and historical payloads match the project-owned inputs.
- Current decoding covers model-free blocks with the included ZPAQL
  postprocessor and basic C/D/H/I journaling. The postprocessor persists
  across segments within one block, and ZPAQL opcode handling follows the
  published opcode table. Multipart concatenation and AES-256-CTR/Scrypt
  decryption are integrated through the public Opener path. Remaining
  streaming edge cases and full conformance testing are still required.
- Context-model components and arithmetic decoding are implemented. The
  public-ABI journal test and small official ZPAQ 7.15 level 1/2 archives pass.
  A new official-tool `x4.0ci1` vector also passes with byte-identical output,
  exercising an ICM followed by an ISSE. The public v2.06 specification says
  the ISSE first weight update uses `P[i]`; controlled tests on this vector
  show that the official 7.15 encoder/decoder behavior instead requires its
  ISSE input `P[j]`. Peare follows the reproducible interoperability result and
  records this specification discrepancy; no third-party implementation code
  is used.
- Adaptive `MIX` and the official level 3/4/5 and Calgary probes remain
  unresolved. Official ZPAQ 7.15 probes at rates 1, 8, 16, 24, and 32 fail;
  rate-0 controls pass. This holds both for a one-input `CONST`/`MIX` stream
  and for the normal `ICM + MIX` model (`sizebits=8`, mask 255). The official
  extractor passes the rate-0 and rate-24 archives with `-test`. The controlled
  rate-0 and rate-24 archives have identical block, model, HCOMP, segment name,
  comment, and source; only the MIX rate parameter and resulting ECD differ.
- Official v2.03 and v2.05 specifications give the same MIX prediction and
  weight-update equations used by the current v2.06-based implementation.
  The earlier v2.01 text has a different ERROR expression and is not a valid
  explanation for the mismatch in ZPAQ 7.15 archives. This source comparison
  does not resolve adaptive MIX conformance.
- The official `calgarytest2.zpaq` compliance archive was downloaded to the
  untracked `tmp/zpaq-calgary-probe/` directory. Its first block declares 22
  model components, including two adaptive MIX components and three MIX2
  components. Peare stops in the first segment with an arithmetic-stream error
  at output byte 22,879, C8=6. This local-only probe confirms a broad-model
  failure; it does not identify which component update diverges.
- A separate official ZPAQD fixture with one `CONST` input and a one-input
  one-cell adaptive MIX also passes the official extractor but fails Peare.
  Its identical rate-zero control passes both the official extractor and
  Peare's public ABI. This removes context indexing, multiple inputs, and
  upstream context models from the failure; the exact adaptive MIX update path
  remains unresolved.
- A separate official ZPAQD 7.15 probe uses a two-cell MIX selected by the
  low bit of `C8` (`sizebits=1`, `mask=1`) with the same CONST input and source.
  The rate-zero archive opens through the public ABI and returns the exact
  payload; the rate-24 archive passes the official extractor but Peare rejects
  it. This confirms dynamic cell selection works when weights are fixed, but
  does not add a new explanation for the already isolated adaptive-update gap.
  Both probe archives are disposable and remain under `tmp/`.
- A further official-tool probe sets `H[0]=1` in HCOMP and uses a two-cell
  MIX with `mask=0`, directing later bytes to cell 1 rather than cell 0. ZPAQ
  7.15 verifies the archive, but Peare rejects it too. The failure is therefore
  not limited to training the first weight cell; the exact adaptive MIX cause
  remains unresolved. The probe is disposable under `tmp/`.
- On 2026-12-04, the same controlled `CONST 180` / one-cell `MIX(rate 24)`
  configuration was generated from the project-owned `input-v2/beta.txt`.
  ZPAQ 7.15 passed `-test`, while Peare returned open failure status 6. The
  failure is therefore not specific to the `alpha.txt` payload.
- Additional local ZPAQD 7.15 probes from the same `beta.txt` isolate the
  adaptive path: `CONST 160` (logit +128), rate 24, passes Peare; `CONST 96`
  (logit -128), rate 24, fails; rate-0 controls at both logits pass. ZPAQ
  7.15 `-test` passes all four. This shows a sign-sensitive adaptive-MIX
  discrepancy in this vector, but does not yet identify its cause. These
  generated probes remain outside Git.
- A temporary trace of the local `CONST 96` beta probe showed the segment's
  `PASS` byte decoded correctly, then decoded the first source byte as `0x50`
  instead of `S` (`0x53`), first differing at bit 7. The later arithmetic
  exhaustion at output byte 118 is a consequence, not the initial divergence.
  The trace was removed; it does not identify the model update causing the bit
  mismatch.
- A prior staged-rate diagnostic reported 27 passes and six strict expected
  failures; flooring the rate-scaled error did not fix the adaptive fixtures.
- The v2.01 PDF's literal MIX expression was tested as a separate diagnostic.
  It updates weights even when `rate=0`, contradicting the rate-zero behavior
  verified by the official fixtures, and caused eight previously passing ABI
  tests to fail. The experiment was reverted; it is not a valid interpretation
  for the standard-conforming reader.
- A direct re-read of the official v2.06 PDF, section 3.6, confirms that the
  current adaptive MIX update uses the published error, rate, input prediction,
  rounding, and clamp. The minimal one-cell fixture also matches the specified
  component indexes, initial weight, context, and decode/update ordering. These
  checks did not identify a code change; adaptive MIX remains unresolved.
- A diagnostic that included the arithmetic decoder's half-unit in the MIX
  training error failed the previously passing P=160 ABI fixture while leaving
  all six strict adaptive-MIX failures. The change was reverted; v2.06 specifies
  the integer `squash(P[i])` term without that half-unit.
- An earlier interval note for this fixture recorded incompatible state values
  and a `65408` threshold; a fresh instrumented ABI run did not reproduce them,
  so that note is withdrawn.
- Additional one-cell vectors pass at `CONST 129` and `CONST 160` but fail at
  `CONST 180` and `CONST 200`; the official extractor passes all. This narrows
  the divergence to a prediction-dependent adaptive MIX case, not a general
  failure to parse or train every MIX configuration.
- A new one-cell `CONST 180` control with MIX rate 0 passes both the official
  ZPAQ 7.15 extractor and Peare's public ABI, with byte-identical output. Its
  companion rate-24 archive is accepted by ZPAQ but not Peare. Temporary
  paired probes at rates 1, 2, 4, 8, 12, 16, 20, 24, 28, and 32 are all
  accepted by ZPAQ and rejected by Peare. This is evidence for an adaptive
  update incompatibility across those tested rates only; other rates remain
  unverified. Only the small rate-0 regression fixture is retained in Git.
- The retained one-byte `Z` probe is not an equal-prediction MIX/MIX2 pair.
  Its MIX header contains CONST 200, giving an initial logit of 288; the MIX2
  control contains CONST 160 and CONST 200, giving an initial logit of 208.
  The official extractor accepts both, while Peare accepts the MIX2 archive
  and rejects the MIX archive. This pair does not isolate a same-prediction
  adaptive MIX difference, so the earlier conclusion based on that comparison
  is withdrawn.
- A controlled ZPAQD fixture now compares a one-input MIX at CONST 180 with a
  two-input MIX2 at CONST 160 and CONST 200. Both have the same initial
  prediction; the MIX2 archive passes Peare's public ABI while the MIX archive
  remains a strict expected failure. This rules out the initial prediction as
  the explanation, but does not by itself prove whether the remaining cause is
  MIX-specific arithmetic or another distinction between the component types.
- A second MIX2 control uses CONST predictions 0 and 416 with rate 12 against
  the CONST-180/MIX-rate-24 case. It matches the initial prediction and the
  ideal first-step output change before integer rounding; its official archive
  also passes Peare's ABI. This further narrows the failure to later MIX state
  evolution or its unconstrained weight representation, not the initial output
  or first gradient scale.
- An official ZPAQD fixture with two identical CONST inputs to a two-input
  adaptive MIX also fails Peare while passing the official extractor. Its
  initial prediction is the same as the one-input probe, confirming that the
  incompatibility is not limited to the `m=1` case. The public-ABI regression
  is recorded as a strict expected failure until the MIX update matches.
- On 2026-12-04, a fresh instrumented ABI run of the direct-file rate-24 probe
  confirmed the entropy stream's initial PASS byte `00` and the first five
  source bits. At C8=43, the known source bit is 0, but Peare predicts logit
  171 (odd probability numerator 61299) and decodes 1. The actual interval at
  that decision has LOW=3649787904, HIGH=3922451725, and CURR=3892029594; the
  minimum odd numerator that selects 1 is 58224, so the current prediction
  crosses the threshold. This confirms a model-state mismatch by that bit, not
  its cause. The known source bit 0 can be selected only at logit 132 or lower
  for that interval. With the one-input MIX prediction formula and input logit
  208, the current logit 171 corresponds to weights 53879..54193, while the
  largest weight compatible with logit 132 is 41905. The gap is far larger than
  a one-unit rounding difference. The earlier threshold/state note above was
  incorrect. A separate arithmetic simulation using only the v2.06 formulas
  also reproduces `00 5D`.
  A temporary trace from the C++11 build reproduced the same MIX weights and
  logit: after decoding the eight zero bits of the `PASS` marker and the first
  five bits of `Z`, the MIX predicts 171 at C8=43, then decodes 1 where the
  source bit is 0. The trace was removed after capture. This confirms the
  documented state is the production model's state, but does not explain why
  the official stream requires a different decision.
  An interval-derived 9/4 learning-rate experiment was tested against the ABI
  suite but broke the passing P=160 control; it was reverted and does not
  justify changing the specified update scale.
  Tested
  alternatives (early rate truncation, truncation toward zero, and using the
  MIX output instead of the specified input for training) do not fix it. The
  implementation now follows the printed rate-scaling order and rounds only
  the final weight adjustment. The controlled probe still fails; on its first
  update both operation orders produce the same weight delta. The remaining
  cause is unknown. A small official-tool rate-24 archive is preserved as a
  regression fixture with a strict expected-fail ABI test; the earlier
  controlled byte-stream probes remain local diagnostics.
- On 2026-12-04, sixteen one-byte archives generated by ZPAQD 7.15 with the
  same CONST-180/MIX-rate-24 model were accepted by both the official ZPAQ
  extractor and the separate `zpaqfranz-open` v66.1a decoder, and rejected by
  Peare's public ABI. The local decoder binary matched its published release
  SHA-256, `6F72AF014DA04D0F17CEB4232CA5128156C76724F9D3CE8E4ADF7EB3B5CB669B`;
  it was used only as an external oracle and is not a project dependency. The
  source bytes covered zero, all-one, alternating,
  and single-transition patterns. A same-byte (`0x5A`) rate-zero archive
  opened through the ABI and returned the exact byte. These temporary probes
  remain under `tmp/zpaq-mix-byte-probes/`; this confirms the adaptive failure
  on minimal segments but does not identify its cause.
- Additional ABI probes narrow the adaptive failure to the general `MIX`
  component: an official adaptive `MIX2` vector passes; a two-input `MIX`
  archive passes at rate 0 and fails at rate 24. Both rate variants use the
  same two-ICM model and source payload, and the official extractor accepts
  both. The new vectors and their generation commands are recorded in the
  fixture README. The exact v2.06 `MIX` update expression in the implementation
  matches the published error scaling, input prediction, rounding, and clamp;
  the remaining interoperability discrepancy is not yet explained.
  An earlier trial of fractional rate scaling also failed. Reviewing the
  specification's printed `ERROR := floor(bit error) * rate / 16` expression
  confirmed that the final weight adjustment is the rounding point, so the
  implementation applies that rational ordering. The adaptive fixtures still
  fail; this is not recorded as a fix.
  Rechecking the MIX prediction against v2.06 confirmed its two nested floor
  operations; an algebraically collapsed dot product is incorrect and was
  discarded. Rechecking the update with one exact rational rounding instead
  of an intermediate floor also left all five adaptive fixtures failing. A
  truncation-toward-zero trial additionally broke the passing P=160 control,
  so it was discarded. The adaptive MIX compatibility failure remains
  unresolved; its cause is not established.
  A separate scratch decoder written only from the public v2.06 equations
  reproduces the P=180 fixture's wrong second byte (`5D` instead of `5A`) and
  then exhausts its ECD input. This points to a gap in the equation or fixture
  interpretation, but does not establish a specification/tool discrepancy.
  Using the MIX2 rate divisor (`32`) for general MIX also failed both fixtures
  and was removed; the specification's MIX divisor remains `16`.
- On 2026-12-04, a clean MSVC C++11 Windows build and the focused ZPAQ plus
  callback-source ABI suites passed (31 passed, 36 skipped, five strict xfails).
  The temporary bit trace has been removed. Rechecking v2.06 sections 3 and 4
  confirms the implementation's probability convention (`squash(P)` is the
  probability of bit 1) and arithmetic interval branch (`CURR <= MID` means
  bit 1). This does not explain the adaptive MIX divergence; no MIX fix has
  been established. A temporary module-only diagnostic confirmed all five
  adaptive MIX fixtures exhaust the ECD while decoding (at output bytes 79,
  82, 196, 745, and 1237); none fails at archive/header parsing. The diagnostic
  was removed after capture. A separate Python recurrence using the known
  fixture payload reproduces the C++ MIX weights and predictions through the
  first wrong bit in the P=180 fixture: at C8=43, the predicted logit is 171,
  but the arithmetic state selects 1 where the source byte `Z` requires 0.
  The current and staged-rate update orders produce identical updates through
  this point. This shifts investigation toward arithmetic-state/ECD
  interpretation; it does not yet identify the cause. All five adaptive MIX
  tests remain unresolved. A separate grammar-based parse of the same fixture
  locates ECD at byte offset 51, extracts 99 bytes, and matches the prefix used
  by the C++ decoder. A standalone Python decoder using the v2.06 arithmetic
  and MIX equations also produces `00 5D`; this rules out a C++-only arithmetic
  or container-boundary mistake, but does not explain the difference from the
  fixture's known source payload. The 99-byte ECD has no four-zero run before
  its final four-byte terminator, so the parser's zero-run boundary does not
  truncate this fixture. Running the same standalone decoder on the
  paired P=160 fixture produces the expected `00 5A`. Byte-level block headers
  for the two controls are identical except for the CONST argument (160 versus
  180); both use one MIX input, rate 24, mask 0, and the same HCOMP.
  Both archives carry the same segment SHA-1, which matches the complete
  project-owned `input-v1/alpha.txt` payload.
- A follow-up audit of the minimal CONST-to-MIX fixture confirms its parsed
  MIX arguments are `sizebits=0, input=0, m=1, rate=24, mask=0`. The arithmetic
  decoder's initial interval, midpoint calculation, bit branch, and byte
  renormalization match section 4 of v2.06. The decode loop predicts all
  components before decoding a bit, updates them afterward, and advances HCOMP
  only after a complete byte, as specified in section 3. This audit finds no
  mismatch in those paths; it does not resolve the adaptive MIX failure.
- An independent code/spec audit on 2026-12-04 found no precise mismatch in
  MIX/MIX2 initialization, prediction, update arithmetic, or bit ordering.
- A separate exhaustive numerical check evaluated all 32,768 `stretch` and
  4,096 `squash` entries from the v2.06 formulas using high-precision decimal
  arithmetic and compared them with the runtime `double` tables. No entries
  differed, ruling out floating-point table generation as this MIX failure's
  cause.
  It noted the extra pre-prediction at C8=0 as an ISSE-specific wording
  ambiguity between sections 3 and 3.8. That pass cannot explain the minimal
  CONST+MIX failure: this model has no ISSE, and MIX recomputes its cache at
  C8=1 before the first modeled bit.
- A one-byte prefix of the project-owned `alpha.txt` was compressed by ZPAQD
  7.15 with the existing CONST-180, one-input adaptive MIX configuration. The
  official extractor returned the exact source byte (`Z`) and its checksum
  matched. Peare instead decoded `0x5D` for the first source byte (`0x5A`), then
  exhausted the arithmetic stream. This confirms the adaptive MIX failure is
  present on the first input byte and is independent of later payload content;
  it does not identify the cause. The reduced archive was temporary and was
  not added as a fixture.
- On 2026-12-04, a neutral-prediction control was generated with ZPAQD 7.15
  from project-owned `input-v1/alpha.txt`, using `CONST 128 -> MIX(rate 24)`.
  The input logit is exactly zero, so its gradient and weight updates are zero.
  ZPAQ 7.15 `x -test` and Peare's public ABI both return the exact payload.
  This covers the no-op adaptive path only; it does not test nonzero-gradient
  MIX training and does not change the known conformance gap.
- The printed MIX update equations were visually checked in the official v2.05
  and v2.06 PDFs. v2.05 floors the rate-scaled error; v2.06 leaves that term
  fractional until the final rounded weight adjustment. The current rational
  update follows the v2.06 equation. A trial that rounded negative half-way
  adjustments away from zero broke the passing P=160 ABI fixture and was
  reverted; the standard's `round` tie rule remains unspecified.
- The official `zpaqd t` trace command traces only the HCOMP or PCOMP ZPAQL
  program; it does not expose MIX predictions, weights, or training updates.
  It cannot serve as an internal-model oracle for the adaptive MIX failure.
  This was confirmed from the official ZPAQ Utilities documentation on
  2026-12-04.
- A trial that expanded `00 00 00 count` sequences in arithmetic ECD was
  rejected: it caused five previously passing ABI tests to fail. The change
  was reverted, restoring the ZPAQ ABI suite to 22 passed and five strict
  expected failures. Do not apply model-free ZRLE handling to arithmetic ECD.
- The public v2.06 SSE equation names `BUF[POS]` for its context but does not
  define that symbol outside MATCH. The decoder's byte-in-progress is `C8`.
  An isolated official ZPAQD 7.15 SSE fixture fails when the context uses the
  decoded prefix with its sentinel bit removed, and passes with `H[i] + C8`.
  The implementation uses `C8`, and the fixture's extracted payload and SHA-1
  match the project-owned input. This is recorded as a specification notation
  ambiguity resolved by an independent conformance vector.
- The published stretch/squash table checksums were independently recomputed
  from the specification equations and match v2.06. This rules out a
  transcription error in those equations, but is not a runtime assertion over
  the compiled lookup tables. A 60-digit Decimal comparison of every entry
  against the source's double-precision formulas found no mismatches: all
  32,768 stretch and 4,096 squash values agree. This still does not identify
  the adaptive MIX divergence.
- ZPAQ 7.15 streaming fixtures now pass the public ABI for one-file and
  two-file archives. The one-file entropy stream ends in a five-zero run: one
  trailing coded zero followed by the four-zero ECD marker. The parser consumes
  the complete zero run so the following EOS marker remains aligned. Payloads
  match the project-owned inputs. This verifies these streaming cases, not all
  streaming variants or adaptive MIX.
- A model-free Level 2 streaming archive produced by ZPAQ 7.15 with `-method
  s4.0` also passes the public ABI and matches its source payload. This is one
  model-free vector, not complete Level 2 conformance.
- Independent ZPAQ 7.15 fixtures exist under `tests/formats/zpaq/fixtures/`;
  their provenance and commands are recorded in that directory's README.
- ABI coverage now includes the independently generated ICM+ISSE sample, an
  ICM+MIX sample with fixed weights (rate 0), three streaming samples, and a
  truncated-segment rejection case. A rate-24 adaptive MIX sample is also
  covered as a strict expected failure. Payloads match project-owned inputs
  for passing cases; adaptive MIX does not pass yet.
- `calgarytest2.zpaq` is a local-only official conformance fixture because its
  embedded corpus redistribution terms have not been established.
- The local conformance fixture is `%TEMP%\Peare-zpaq-calgarytest2.zpaq`
  (1,002,255 bytes, SHA-256
  `B110688939477BBE62263FAFF1CE488872C68C0352AA8E55779346F1BD1ED07E`). The
  official ZPAQ 7.15 executable verified all 14 files and 43 segments with
  `x <archive> -test`. Peare detects the file but does not yet open it
  successfully; its 22 context-model components have not passed conformance.
- The v2.06 specification and official `libzpaq.cpp` were used as references.
  No original source code or external executable is integrated into Peare.
- The probability tables generated by the native C++ implementation are
  checked against both published v2.06 checksums before model initialization;
  the current Windows Release build passes those checks.
- Last verified locally on 2026-12-04: `tools/build/build_windows.bat` completed
  in C++11 mode. `python -m pytest -c tests/pytest.ini -p no:cacheprovider
  tests/test_zpaq_abi.py -q` passed 26 tests and reported six strict expected
  failures for adaptive MIX. The run emitted one AnyIO pytest deprecation
  warning. The ABI suite includes single-file, multiple-file, and model-free
  streaming, journaling deletion/history, and truncated-segment rejection.
  These checks do not establish full conformance.
- On 2026-12-04, the official ZPAQD 7.15 extractor wrote the failing
  `mix-one-input-p180-v1.zpaq` payload to a temporary output file; its SHA-256
  matched the project-owned `alpha.txt`. A separate public-ABI sweep of 17
  official-tool archives with fixed CONST predictions (values 0 through 240
  in steps of 16, plus 255) passed every decode and payload comparison. This
  validates the tested fixed-probability arithmetic range but does not explain
  the adaptive MIX failure, which remains localized to model state/update.
- On 2026-12-04, the MIX update was changed to preserve the fractional
  `rate / 16` factor through the final weight rounding, as written in the
  public specification. The C++11 Windows build passed; the ABI suite remains
  28 passed, 36 skipped, and five strict expected failures, so this change did
  not resolve adaptive MIX conformance.
- The earlier correction claiming the typeset v2.06 equation floors the full
  scaled error was itself incorrect: the typeset formula closes `floor()` after
  the bit error, before `* rate / 16`. The source has been restored to the
  fractional-rate expression and the failed ABI result is recorded above.
- On 2026-12-04, a local ZPAQD 7.15 probe using `CONST 0 -> MIX(rate 64)` and
  project-owned input exercises a negative input prediction whose first
  weight update is a positive half-integer. The
  official extractor accepts it; Peare rejects it under both current
  half-toward-positive-infinity rounding and a temporary half-toward-zero
  variant. The public v2.06 specification defines `round(x)` as
  `floor(x + 1/2)`, so the temporary variant was diagnostic only and is not a
  valid implementation candidate. The paired rate-zero fixture passes Peare,
  while the adaptive fixture fails; this isolates the failure to adaptive
  weight training on negative predictions, not the tie rule. The 173-byte
  adaptive archive is retained as `mix-one-input-negative-tie-v1.zpaq` with
  source and tool provenance in the fixture README. The ZPAQD executable
  remains local-only under `tmp/zpaq-tools/`.
- The official ZPAQ history describes v7.15 as a JIT-assembly and Mac install
  fix; it does not document a MIX algorithm change. Both official v7.15
  executables (`zpaqd d` and `zpaq x -test`) accept the paired adaptive and
  rate-zero samples. They share the release family and are not independent
  implementations; this verifies producer acceptance, not independent
  conformance.
- On 2026-12-04, an official ZPAQ 7.15 journaling archive with two identical
  files was added as `journal-deduplicated-files.zpaq`. The tool reports one
  shared fragment, `-test` extraction passes, and the public ABI returns both
  paths with the original payload and matching SHA-256. This covers fragment
  reuse; broader rollback cases remain unverified.
- On 2026-12-04, ZPAQ 7.15 created `journal-deleted-file.zpaq` with two
  updates, adding `alpha.txt` and `beta.txt` then deleting `beta.txt`. The
  official `list -all` reports the tombstone; Peare's public ABI hides the
  deleted latest entry while preserving the previous `beta.txt` version and
  its exact payload. Broader rollback and deletion-history cases remain
  unverified.
- On 2026-12-03, official ZPAQD 7.15 created isolated MATCH, AVG, and SSE
  archives from project-owned input using the configurations in
  `tests/formats/zpaq/configs/`. The official extractor and the public ABI
  verified all three, including exact payload hashes.
- The original ZPAQ 7.15 writer source (`zpaq.cpp`, add/repack index emission)
  shows a transaction may contain multiple I blocks: the writer flushes its
  index buffer after 16,000 bytes and continues with incrementing block names.
  Peare now accumulates records across these blocks. The authentic
  `journal-multiple-index-blocks.zpaq` fixture has two I blocks and 700 empty
  members; an ABI test checks every path and payload.
- On 2026-12-03, public `open_parts` support was added for ordered ZPAQ
  segments. The factory reads the 20-byte locator prefix required to identify
  locator-form archives; an ABI callback test presents one official-tool
  two-file archive as three byte ranges and confirms both extracted payloads
  and SHA-256 values. A second ABI test splits an official encrypted fixture
  into two callbacks and confirms decryption across the part boundary. Malformed
  part order still needs an explicit negative test.
- On 2026-12-03, native ZPAQ decryption was added using the published
  SHA-256(password), Scrypt(N=16384, r=8, p=1), and AES-256-CTR construction.
  The independent encrypted fixture opens with its documented fixture password
  and matches the project-owned input; no-password and wrong-password status
  tests pass. Ciphertext has no authentication, so a wrong password is
  identified by failure to decode a valid ZPAQ header, not by an integrity tag.
  Encrypted files require a `.zpaq` name because encryption removes the format
  signature; this is a documented detection exception.
- The v2.06 section 2 grammar gives little-endian model-free lengths and does
  not include a zero-sized block in its ECD sequence; section 4 says model-free
  decoding returns EOS when the current block length is zero. The integral
  `unzpaq206.cpp` reference decoder and `libzpaq` 5.00/7.15 instead read
  big-endian lengths and use a zero-sized block before the separate segment
  EOS. The 7.15 writer confirms that observed framing. The pure-Go
  implementation's published interop tests also use big-endian lengths but
  it describes itself as a `libzpaq` port; it is not independent evidence.
  This source/specification discrepancy does not prove little-endian archives
  invalid. Peare accepts both byte orders and both endings, preferring a
  structurally valid little-endian parse; official-writer ABI fixtures cover
  big-endian framing, while little-endian still lacks an independent archive
  fixture. Candidate framing must reach a valid segment marker or block
  boundary. An official-writer ABI fixture guards against payload bytes
  mimicking a false little-endian EOS and EOB. Journaling payload integers are
  little-endian.
- The generated two-update journal has model-free C/D/H blocks and a ZPAQL
  postprocessor in its I block. Implementing POST/ZPAQL is therefore required
  even for this small independent-tool fixture.

## Source-to-evidence inventory

Latest recorded local check on 2026-12-07: `tools/build/build_windows.bat`
succeeds in MSVC C++11 mode; `py -m pytest -c tests/pytest.ini
-p no:cacheprovider -q tests/test_zpaq_abi.py tests/test_callback_source_abi.py
-k zpaq` reports 65 passed, 43 deselected. This includes exact-release 6.00
TINY, SOLID, and two-update journal fixtures, SFX, multi-index transaction,
ambiguous model-free framing, four-update history fixtures, writer-generated
coverage of valid ZPAQL opcode families, both outcomes of short and long
conditional branches, the positive short-offset limit (`JF +127`), and loop
execution. The `-128` boundary remains untested.
The complete official Calgary archive's 14 payloads match ZPAQ 7.15
byte-for-byte, as recorded at the top of this file.

The rate sweep recorded below predates the MIX predictor correction and is
historical, not the current result. It used the first byte of the project-owned
input, `CONST 180`, one-input MIX, and rates 0 through 64. ZPAQ 7.15 `-test`
accepted all 65 archives. Peare's public ABI decoded rate 0 correctly and
rejected rates 1 through 64 before the correction. Any remaining sweep outputs
are disposable diagnostics, not fixtures.

| Area | Source status | Independent ABI evidence |
| --- | --- | --- |
| Streaming | File segments and concatenation are exposed lazily through `IByteStore`; decoded output spills from memory to a temporary file after 1 MiB. | All 14 official Calgary files match official ZPAQ 7.15 extraction by path, size, and SHA-256; total output crosses the spool threshold. Focused one-file, multi-file, model-free, and malformed-stream ABI tests pass. |
| Model components | CONST, CM, ICM, MATCH, AVG, MIX2, MIX, ISSE, and SSE are implemented; generated squash/stretch tables enforce published checksums. | Independent ABI fixtures cover each component family; Calgary also exercises large combined models and adaptive MIX. No exhaustive parameter-space claim is made. |
| ZPAQL and POST | HCOMP, PCOMP, and POST interpreters are implemented with memory, bounds, and instruction limits. Direct audits against original `libzpaq.cpp::ZPAQL::execute()` from ZPAQ 6.00 and 7.15 confirm opcode families, operand widths, 8/32-bit memory semantics, relative and long jumps, and HALT/OUT behavior. The 255-state `sns` table matches both transitions for every state. Original source is reference-only, not integrated. | Official-writer `vm-opcode-coverage-v1.zpaq` exercises valid HCOMP register, memory, assignment, ALU, and hash opcode families; `vm-branch-outcomes.zpaq` exercises both outcomes of `if`, `ifnot`, `ifl`, and `ifnotl`; `vm-control-flow.zpaq` adds relative/long branches, a loop, and segment-end input; `vm-branch-offset-limits.zpaq` exercises `JF +127`. All pass through the public ABI. The `-128` boundary and all operand combinations are not exhaustive. |
| Journaling | C/D/H/I parsing and payloads use positioned store reads; fragments and reconstructed files are lazy slices/concatenations. Supports standard and 6.47 `-fragile` D-blocks, SHA-1 checks where present, deletion history, versions, safe path normalization, incomplete-update rollback, and multiple I blocks per transaction. | ABI tests cover the authentic 6.47 fragile writer fixture and the listed journal cases. All 14 files from an official-writer Calgary journal (57 fragments; 3,141,858 decoded D-block bytes) match source paths, sizes, SHA-256, and payload bytes. The interrupted-writer sample preserves committed state at every partial locator/signature byte, after the C block, and at several D-block offsets; the reference rejects a complete signature with a truncated header. |
| Integrity | Segment and fragment SHA-1 checks are implemented. | Valid official hashes pass and one-byte-corrupted segment and fragment hashes are rejected through the ABI. |
| Encrypted archives | Native Scrypt and AES-256-CTR decryption through a bounded-read store; password flows through the Opener API. | Independent encrypted fixture passes with its fixture password; missing and wrong passwords return distinct statuses. Encrypted multipart callback reads pass across a part boundary. Detection requires `.zpaq` because ciphertext has no magic. |
| Multipart archives | The public `open_parts` path exposes ordered sources through `ConcatStore` and parses them without copying the complete archive. | Plain three-part and encrypted two-part callback-source tests pass; reversed orders are rejected. |
| Model-free chunk lengths and termination | Parses little- and big-endian lengths, with either direct segment EOS or a zero-sized block terminator; the v2.06 grammar and section 4 disagree about the zero-sized terminator. Candidate framing must lead to a valid segment/block boundary. | The official Calgary journal has five Level 2 blocks with zero model components; all 14 files match the official extractor through the public ABI. Official-writer fixtures cover 65,535-, 65,536-, and 65,537-byte data lengths plus payload bytes that mimic a false little-endian EOS. No independent little-endian archive vector has been found. |
| Level 1/2 header constraints | Accepts levels 1 and 2; rejects Level 1 when the header declares zero model components. | Valid independent Level 1 and Level 2 fixtures pass; a malformed Level 1 model-free header is rejected through the ABI. |
| Component header constraints | Validates component references and SSE start/limit bounds. | All nine model families have independent output fixtures; an invalid SSE range mutated from its valid fixture is rejected through the ABI. |
| Embedded/self-extracting archives | Scans for the 13-byte block locator before parsing and between blocks, matching the documented `writeTag()` discovery behavior. | `libzpaq.cpp::Decompresser::findBlock()` rolling-hashes the 13-byte locator plus `zPQ`; Peare searches for the same locator and validates the following signature/header. The public-domain zpsfx 1.01 stub plus an official ZPAQD 7.15 streaming archive is retained as `stream-sfx-stub-v1.sfx`; the stub extracted `alpha.txt`, and Peare's public ABI test checks its exact bytes. |

Do not treat “source status” as a compatibility claim. Keep the module out of
full-support claims until the unresolved and unverified rows have ABI evidence.

## Integration

Format detection, `ModuleFactory` dispatch, the C ABI format mapping, CMake
sources, and public-ABI tests are integrated. Keep implementation details in
this module; update the format matrix when support claims change.

## References

- https://www.mattmahoney.net/dc/zpaq.html
- https://www.mattmahoney.net/dc/zpaqutil.html
- https://www.mattmahoney.net/dc/zpsfx101.cpp
- https://mattmahoney.net/dc/zpaq206.pdf
- https://mattmahoney.net/dc/unzpaq206.cpp
- https://github.com/zpaq/zpaq/blob/master/libzpaq.cpp
- https://github.com/zpaq/zpaq/blob/master/zpaq.cpp
- https://github.com/zpaq/zpaq/blob/6.47/zpaq.cpp
- https://github.com/morsuning/zpaq-go/blob/main/coder.go
- https://github.com/morsuning/zpaq-go/blob/main/interop_test.go
