# ZPAQ fixtures

`journal-two-updates.zpaq` was created with the independent ZPAQ 7.15
Windows command-line archiver by Matt Mahoney. The input files are the
project-owned text files in `input-v1` and `input-v2`. The archive contains
two journal updates; the second replaces `alpha.txt` and adds `beta.txt`.
It was created with method 1; the second add used `-force` because the
project-owned inputs have fixed checkout timestamps. ZPAQ 7.15 reported two
versions and passed `zpaq extract ... -test`.

The commands were run from a temporary directory containing the source files:

```text
zpaq add journal-two-updates.zpaq alpha.txt -m1
zpaq add journal-two-updates.zpaq alpha.txt beta.txt -m1 -force
```

`journal-fragile-6.47.zpaq` was created by the original ZPAQ 6.47 writer from
the project-owned `input-v1/alpha.txt`, `input-v2/beta.txt`, and
`input-endian-ambiguous-v1.bin`, using `-fragile -method 1`. It contains one
D-block with three fragments. This historical option omits D-block locator
tags, checksums, and the redundant fragment-size list; fragment sizes remain
in the H-block. The original 6.47 reader extracted all three files, and their
SHA-256 hashes matched the inputs. Its `test` command correctly reports the
D-block as unchecked because fragile archives do not carry the normal segment
checksum. Peare's public ABI test checks the exact paths, sizes, SHA-256 hashes,
and bytes. Archive SHA-256:
`41BFA9D2BC541ACEEED0EA36DED11F22DBF07AD54CF7C1896D11F5969812D4DE`.

The archive was generated in a scratch directory with the source file copied
there:

```text
zpaq add fragile.zpaq alpha.txt beta.txt input.bin -fragile -method 1 -threads 1
```

`standard-method-0.zpaq` through `standard-method-5.zpaq` were each created
with the independent ZPAQ 7.15 Windows writer from the project-owned
`input-v1/alpha.txt` and `input-v2/beta.txt`, using the corresponding standard
method 0 through 5. ZPAQ 7.15 extracted and checksum-tested every archive.
Peare's public ABI test compares both extracted files byte-for-byte with those
inputs. SHA-256 values by method:

| Method | SHA-256 |
| --- | --- |
| 0 | `499969176E0CDCF3526639C3BFA50F978A840F31A536721D88754DB58DAD1EDB` |
| 1 | `0147DD022365D8F4433C69D2DF40E02FC380654C154EDB758DA07F01A4409D24` |
| 2 | `CE280F0E3B542DF9AD6843567D879D7A7F527F1EF38F830C42BD3E775FBFF301` |
| 3 | `8621EFCE54EC8B08AB1936D42E5E84E3F476815FC5538C2D1AF13F8EBE5D2449` |
| 4 | `284ECC0FD4447EC989B6B89B8B25BC9CC63A11D727703F6A49D8E5E01855FF2A` |
| 5 | `0C8A1A67C9CB659575B765AE4DF3A4CA501961D7E61E2F0A02488B868B7DC742` |

`journal-multipart-update-1.zpaq` and `journal-multipart-update-2.zpaq` were
created as separate physical parts by the independent ZPAQ 7.15 writer using
the `journal-part-*.zpaq` pattern. The first part contains the project-owned
`input-v1/alpha.txt`; the second appends its replacement from
`input-v2/alpha.txt`. ZPAQ 7.15 lists both revisions and passes `extract -test`
when given the wildcard pattern. Peare's public callback-source ABI test opens
the two physical files as ordered parts and checks both exact payloads.
SHA-256: `936142220EE28D8606FDDE59F4252E37F921797C0210F624F9679DA70392E138`
and `64960ADAB46BFA50D7FF39D9A7A7DA9AB07E3C460237F63ACBDBFCB5F09C8987`.

`journal-interrupted-update.zpaq` was made by copying `journal-two-updates.zpaq`
and starting a third update with the independent ZPAQ 7.15 writer. Its input
was 32 MiB of random bytes generated outside the repository. The writer process
was terminated after it began appending the update, before it rewrote the
transaction C block with the committed data size. ZPAQ 7.15 `list` reports
`Incomplete transaction ignored` and exposes the same committed files and
versions as the base archive. The ABI test also checks prefixes before the
incomplete transaction, every partial byte prefix of its locator/signature,
after its C block, and at several offsets inside its D block; each accepted
prefix exposes the same committed state. A complete `zPQ` signature without
its header is rejected by both Peare and the reference reader. This is a
genuine writer-interruption artifact, not a hand-built archive. SHA-256:
`471A381640C94984A8C7E4B8822C91CD3FFC1AC61786FA760A6938B556B5C688`.

`journal-multiple-index-blocks.zpaq` was created by the independent ZPAQ 7.15
Windows command-line archiver from 700 small text files in one transaction. Its
index exceeds the writer's 16,000-byte buffer and is emitted as two I blocks
(`jDC20261206190210i0000000001` and `jDC20261206190210i0000000002`). The
official `zpaq list` reports all 700 files and `zpaq x ... -test` passes. The
files contain `payload-NNNN` for indices 0000 through 0699. Peare's public ABI
must list all paths and return each exact payload. SHA-256:
`CA8A75811A561F814834F3BC179A9E71792AE15A570866F3AA7A64ED2C9B92E7`.

`journal-deduplicated-files.zpaq` was created with the independent ZPAQ 7.15
Windows command-line archiver from two identical copies of the project-owned
`input-v1/alpha.txt`, named `alpha.txt` and `duplicate.txt`. ZPAQ reported one
fragment shared by both file records; `zpaq extract ... -test` passed. Peare's
public ABI reads both names and returns the original payload bytes for each.
The archive SHA-256 is `8297FFFC7234FB4F3CFE05FC845F79F7109BB6BF33DAD23188A060FB3E4BEB7B`.

`journal-deleted-file.zpaq` was created with the independent ZPAQ 7.15
Windows command-line archiver from the project-owned `alpha.txt` and
`beta.txt` inputs. The first update adds both files; the second update removes
`beta.txt`. ZPAQ 7.15 `list -all` reports the deletion, and `extract -test`
passes for the archive. The test verifies the latest state omits `beta.txt`
while its earlier version remains readable. SHA-256:
`2BF5F52F815843B8D6607D699F4F60359C26E5D56AE358E4748F780ED2F99D01`.

`journal-four-updates-readd.zpaq` was created by the independent ZPAQ 7.15
writer from project-owned inputs. Across four updates, `source/alpha.txt`
changes twice after its initial version; `source/beta.txt` is deleted, then
re-added. `zpaq list -all` reports four revisions and seven file/directory
records; `zpaq extract ... -test` passes. `zpaq extract -all 4` produced all
five file versions, and each SHA-256 matched its project-owned source input.
The ABI test verifies all three alpha payload versions and both beta payload
versions. SHA-256:
`4E6244BC1C2D87E2A7BE1188392401F0DE01F64493F55E53E8F0C2272994243F`.

Generation commands, run from a scratch directory with a `source` subfolder:

```text
zpaq64 add delete-probe.zpaq source -method 1 -t1
del source\beta.txt
zpaq64 add delete-probe.zpaq source -method 1 -t1
```

The commands were run from a temporary directory containing the two copies:

```text
zpaq a dedupe.zpaq alpha.txt duplicate.txt -m1 -t1
zpaq x dedupe.zpaq -test -t1
```

`encrypted-one-file.zpaq` was created from project-owned `alpha.txt` using
ZPAQ 7.15, method 1, and the fixture-only password `peare-fixture-test-key`.
Listing and `zpaq extract ... -test` both passed with that password.

`model-isse-v1.zpaq` was created from project-owned `input-v1/alpha.txt` by
ZPAQ 7.15 with the public custom-model option `-method x4.0ci1`. This is a
small independently generated vector that exercises an ICM followed by an
ISSE and is accepted by the same ZPAQ 7.15 executable with `extract -test`.

`isse-sizebits3-beta-v1.zpaq` was created by official ZPAQD 7.15 from the
project-owned `input-v2/beta.txt` with `../configs/isse-byte-context-size3.cfg`.
ZPAQD extracted the archive and verified its segment checksum. Peare's public
ABI returns the exact 48-byte payload. Archive SHA-256:
`2F3033115524BE512646E8333A887B4832197E23926C66F80F5DDD6619C52207`.

`isse-context-tie-v1.zpaq` was created by the independent ZPAQD 7.15 tool from
project-owned `input-v1/alpha.txt` using `../configs/isse-context-collision.cfg`.
It uses a four-row ISSE context table and the HCOMP byte context, exercising
replacement ties in `find()`. ZPAQ 7.15 `extract -test` and Peare's public ABI
both return the exact 79 source bytes. SHA-256:
`49F45E82B53C95ADAF2E3D8E052F181FA2398F783976396CE863599162F867AF`.

`cm-small-v1.zpaq` was created from project-owned `input-v1/alpha.txt` with
ZPAQD 7.15 and the spec-derived configuration `../configs/cm-small.cfg`.
ZPAQ 7.15 `extract -test` and Peare's public ABI both pass. The archive's
SHA-256 is `422107A36CC68E59657032826885866179316A9741B6F0F62B0673BC6DA41CB4`.

`model-match-small-v1.zpaq`, `model-avg-small-v1.zpaq`, and
`model-sse-small-v1.zpaq` were created from the same project-owned input using
ZPAQD 7.15 and the corresponding small configurations in `../configs/`.
Each configuration isolates the named component after a CM or CONST input.
The official `zpaq x ... -test` succeeds for all three. SHA-256 values:

- MATCH: `52C6146AFD8432C29DEC2A29C35DD0E1532FFB4652D0250455453C3D733A745F`
- AVG: `D14785CF8A6FB26318B82E6D1D6774D51833CEBC762EA4F9C3BAEB6EBFAB4885`
- SSE: `09F88AAFD21D368D6BAF00B475ECB9E9885CA98952ADE9EC678ABDC43572771B`

`model-mix-rate0-v1.zpaq` was created from project-owned
`input-v1/alpha.txt` by ZPAQ 7.15 with `-method x4.0c0m8.0`. It exercises an
ICM followed by a one-input MIX with rate 8. ZPAQ 7.15 `extract -test`
and Peare's public ABI both pass.
The archive records an absolute Windows source path; Peare removes the drive
and root prefix from the exposed member name.
Its SHA-256 is `42B4132949F637B57B93AE8958681CF8F9740525055FC5147DDEDE8652F975E8`.

`adaptive-mix-rate24-v1.zpaq` was created from the same project-owned input
with the official ZPAQ 7.15 Windows executable and `-method x4.0c0m0.24`.
The official `extract -test` and Peare's public ABI both pass.
SHA-256: `3D3FF8E206C04DC2647B7797389E3FAF9F2DD217E5C59B113E0456CFA40441D5`.

`adaptive-mix2-rate24-v1.zpaq` was created from the same input with ZPAQ 7.15
and `-method x4.0c0t0.24`. Its block uses an adaptive MIX2 component. ZPAQ's
`extract -test` and Peare's public ABI both pass. SHA-256:
`0778FDEED7A7A5E813263AA7B2AA41E96291EF79E08DA24BEF6474E63C4FEE0D`.

`mix2-sizebits1-mask0-v1.zpaq` was created by the official ZPAQD 7.15 from
`input-v1/alpha.txt` using `../configs/mix2-sizebits1-mask0.cfg`. It uses a
two-cell adaptive MIX2 with `mask=0`, so each bit selects the same context
cell. The official `zpaq x -test` and Peare's public ABI both return the exact
source bytes. This fixture covers context-mask selection for a multi-cell
MIX2 table.

`adaptive-mix-one-input-v1.zpaq` was created with ZPAQD 7.15 and
`../configs/mix-one-input.cfg`. It uses a single CONST input to an adaptive
one-input MIX, removing context-model and multi-input effects. ZPAQ's
`extract -test` and Peare's public ABI both pass. SHA-256:
`4E43061461FD84A9B9E9135FB4D66DDB9E7D1A401803B5EA5822657F9D88F55A`.

`mix-one-input-negative-tie-v1.zpaq` was created with the official ZPAQD 7.15
Windows executable from project-owned `input-v1/alpha.txt` using a config with
`CONST 0` followed by one-input `MIX(rate 64)`. This exercises a negative
input prediction whose first weight update is a positive half-integer under
the published `round(x) = floor(x + 1/2)` rule. ZPAQD 7.15 extracted the
original payload and verified its SHA-1, and
the ZPAQ 7.15 executable accepts it with `x -test`; these binaries are from
the same release family, not independent implementations. Peare's public ABI
also passes. The executables are not included. SHA-256:
`EFC0F8389DAED57839149D241990BFB7E39D271B1CC9BBC1DAE9899F416F0785`.

`mix-one-input-negative-rate0-v1.zpaq` uses the same `CONST 0`, input file,
and one-input MIX, with rate zero. ZPAQD 7.15 extraction and ZPAQ 7.15
`x -test` verify the original payload; Peare's public ABI passes as well.
Together with the rate-64 fixture above, this exercises adaptive weight
training for a negative-prediction case. Both ABI checks pass. SHA-256:
`26D87A15029B386155158CF7F83C0F3135BC15AD3460B2E3A65517BE6BEE7C05`.

`mix-one-input-rate0-v1.zpaq` uses the same CONST and one-cell MIX model with
rate zero, using `../configs/mix-one-input-rate0.cfg`. The official extractor
and Peare's public ABI both pass. Paired with the rate-24 vector above, this
provides a rate-zero control for adaptive MIX. SHA-256:
`6A2DBF52765E6FC2CEE266D596C8E102297418F3D6F85B0151D5B4700285B5E5`.

`mix-one-input-p160-v1.zpaq` and `mix-one-input-p180-v1.zpaq` use the same
one-cell adaptive MIX, with CONST values 160 and 180 respectively. The
official extractor and Peare's public ABI verify both. SHA-256 values:

- CONST 160: `B9B349CCB21292A7233F4972500F5461A511863F28018D0AE203EE149ECF2462`
- CONST 180: `77C178480817E0D482311CA6856E98F359AC6C29476D5A2A76BDC3068EE84297`

`mix-one-input-p180-rate0-v1.zpaq` uses CONST 180 with the same one-cell
MIX, but rate zero. ZPAQD 7.15 created it from `input-v1/alpha.txt` using
`../configs/mix-one-input-p180-rate0.cfg`. ZPAQ 7.15 `extract -test` and
Peare's public ABI both pass. Paired with the P=180/rate-24 fixture, this
confirms the prediction range and stream decode when weight training is off.
SHA-256: `30E4402AAA367807F19C675B5B311E9A1816215D359A95EB43BCA2C4481FCF9A`.

`mix-one-input-neutral-v1.zpaq` was created by ZPAQD 7.15 from the
project-owned `input-v1/alpha.txt` using
`../configs/mix-one-input-neutral.cfg`. Its one-input MIX has CONST 128 and
rate 24. Since CONST 128 predicts logit zero, the weight gradient is zero;
this is a neutral-prediction control, not evidence for nonzero-gradient
adaptive training. ZPAQ 7.15 `x -test` and Peare's public ABI both return the
exact input. SHA-256:
`0A709F754B8AB7D87F3F6E3A40E251D079E17E5CF6A590B5E99D0CE2D9DA8B09`.

`mix2-const-p208-v1.zpaq` uses two CONST inputs (160 and 200) feeding a
one-cell adaptive MIX2, generated with ZPAQD 7.15 and
`../configs/mix2-const-p208.cfg`. Its initial prediction matches the
CONST-180, one-input MIX control above, while using MIX2's adaptive weight
update. ZPAQ 7.15 `extract -test` and Peare's public ABI both pass. SHA-256:
`7F54947CAF05327B5A3C68840CD99834DD1F55B3079704CE538759C8A1D1B376`.

`mix2-const-p208-matched-rate-v1.zpaq` uses CONST predictions 0 and 416
(CONST values 128 and 232) with MIX2 rate 12. This gives the same initial
prediction as the one-input CONST-180/MIX-rate-24 case and the same ideal
first-step output change before integer rounding. The official extractor and
Peare's public ABI both pass. SHA-256:
`27970A5E51AB261A242558391D4AFBCDD4F29F3BCA61A129307DEE52751DA1EB`.

`mix-two-identical-inputs-v1.zpaq` was created by ZPAQD 7.15 with
`../configs/mix-two-identical-inputs.cfg` from the project-owned
`input-v1/alpha.txt`. It has two identical CONST inputs to a two-input adaptive
MIX, so its initial prediction is unchanged while the MIX has multiple weights.
The official `zpaq x ... -test` and Peare's public ABI both pass. This covers
a two-input adaptive MIX. SHA-256:
`B231996C727C2B54CB847218679C6E758F3816272D171A9092FE99618FC899ED`.

`mix-two-inputs-rate0-v1.zpaq` and
`adaptive-mix-two-inputs-rate24-v1.zpaq` were created from the same input with
ZPAQ 7.15 using `-method x4.0c0c0m0.0` and `-method x4.0c0c0m0.24`.
Their model has two ICM inputs followed by a two-input MIX. Both pass ZPAQ's
`extract -test`; Peare's public ABI reads both archives successfully.
SHA-256 values are `B459A29CC24988497DCC93EF60CD4C1661A3C72A89A01A613508BFFD8FB9BE03`
and `AB6FEF6A503C906E55026C328595ADBF8A5381598FAEB5670411CAC046024951`,
respectively.

`stream-mix-rate0-v1.zpaq` was created from project-owned
`input-v1/alpha.txt` by ZPAQ 7.15 with `-method s4.0c0m0.0`. It exercises a
streaming archive and an entropy stream whose final zero run crosses the ECD
terminator boundary. ZPAQ 7.15 `extract -test` passed.
SHA-256: `39004723D6BBCAFDFB2C990D86927A6D7A73E9A6284A0BFF51FBB6C49D86952B`.

`stream-two-files-v1.zpaq` was created by ZPAQ 7.15 with
`-method s4.0c0m0.0` from project-owned `input-v1/alpha.txt` and
`input-v2/beta.txt`. It contains two named files in one streaming archive.
ZPAQ 7.15 `extract -test` passed.
SHA-256: `D037E3F48D0AFC48060C7D733D2A7C874D27991B83F72936F85068E46CB0AB0D`.

`stream-sfx-stub-v1.sfx` was assembled using the documented ZPAQ SFX layout:
the public-domain `zpsfx` 1.01 Windows stub, compiled from its published
source, followed by a streaming archive created by the official ZPAQD 7.15
tool from `input-v1/alpha.txt`. The SFX stub extracted the file successfully;
its SHA-256 is `CE0E8506B0FE903FB58BDC2C81D55A4A9BF21796E872F6CCCC303ED1B26E6663`.
The Peare public ABI fixture test checks the exact extracted bytes. The stub
source and ZPAQD executable are generation/oracle tools only; neither is used
by Peare at runtime.

`stream-model-free-v1.zpaq` was created from project-owned
`input-v1/alpha.txt` by ZPAQ 7.15 with `-method s4.0`. It exercises a Level 2
streaming block with no context-model components. ZPAQ 7.15 `extract -test`
passed.
SHA-256: `C4C75239B524285814C386E3CE17E07D24897F214825E3566E6EA5D7D22D808E`.

`stream-model-free-endian-ambiguous-v1.zpaq` was created by the independent
ZPAQ 7.15 Windows writer with `-method s4.0` from
`input-endian-ambiguous-v1.bin`. The 65,535-byte source is zero-filled except
for bytes 259 (`0xFE`) and 260 (`0xFF`); these make a false little-endian parse
appear to contain both an EOS and EOB inside the first big-endian chunk.
ZPAQ 7.15 `extract -test` passes, and Peare's public ABI returns the exact
source bytes. Archive SHA-256:
`15C81A25C232B92CBA0AE298405BB43C44DE437807A59A9A889424FD4175412E`.

`model-free-chunk-boundaries.zpaq` was created by the independent ZPAQ 7.15
Windows writer with `-method 0` from three lengths of the project-owned
`input-endian-ambiguous-v1.bin`: 65,535, 65,536, and 65,537 bytes. This
exercises a stored chunk immediately below, exactly at, and immediately above
the writer's 64 KiB chunk size. ZPAQ 7.15 `extract -test` passed; its extracted
files matched all three input hashes. Peare's public ABI test checks the exact
file bytes and hashes. Archive SHA-256:
`4DCDF440CB1BBA5962813151DDC3FF1460140E8CD12C42973BD218BEA7980DF9`.

`pcomp-stock-method1-v1.zpaq` was created by the independent ZPAQ 7.15
Windows command-line archiver from project-owned `input-v1/alpha.txt` with
`-method 1`. Its stock postprocessor is a nontrivial multi-instruction PCOMP
program. Both ZPAQ 7.15 extraction and Peare's public ABI return the exact 79
source bytes; SHA-256: `62A936AABB954DFCC5A6B4DACF15B22D5B00DFFF7DBFBC6D139CF65F025C2481`.

`vm-control-flow.zpaq` was created by the independent ZPAQ 7.15 development
writer from `input-v1/alpha.txt` using `../configs/vm-control-flow.cfg`.
HCOMP exercises IF/ELSE; PCOMP exercises long conditional branches, a loop,
and the end-of-segment input. The writer reported no postprocessor mismatch,
and `zpaq x -test` passed. Peare's public ABI returns the exact 79 source
bytes. Archive SHA-256:
`A4AADE0E6B599D782F4EAD369C75567934ABA5ADCFB9BEA4444E1D73C0FA809A`.

`vm-branch-outcomes.zpaq` was created with the official ZPAQ 7.15 development
writer from project-owned `input-v1/alpha.txt` using
`../configs/vm-branch-outcomes.cfg`. HCOMP exercises both outcomes of `if` and
`ifnot`; PCOMP exercises both outcomes of `ifl` and `ifnotl`. The writer
reported no postprocessor mismatch, `zpaq x -test` passed, and official
extraction matches the 79-byte input. Peare's public ABI checks the exact
payload. Archive SHA-256:
`A7642FFEC5E5373A31F0B9AC6E11B11A20DD5EDE635CB9DA9633EC7BE15190D9`.

`vm-opcode-coverage-v1.zpaq` was created with the official ZPAQ 6.00 Windows
writer from project-owned `input-v1/alpha.txt` using
`../configs/vm-opcode-coverage.cfg`. Its HCOMP executes the valid register,
memory, assignment, arithmetic, comparison, and hash opcode families; the
existing `vm-control-flow.zpaq` separately covers conditional branches and a
loop. ZPAQ 6.00 extracted and verified the source bytes. The public ABI test
checks path, size, SHA-256, and exact payload. Archive SHA-256:
`354E3007AB1250D97245A791B604FB8977D938F3973FFCF3DB10534019EFB516`.

The archive was generated in a scratch directory with the source and config
copied there:

```text
zpaq -add opcode-coverage.zpaq alpha.txt -method vm-opcode-coverage -threads 1
zpaq -extract opcode-coverage.zpaq
```

The official `calgarytest2.zpaq` compliance archive is kept outside the
repository because its embedded Calgary corpus redistribution terms have not
been established. It is an additional local-only reference fixture.

`tiny-mode-zpaq-6.00-source-v1.zpaq` and
`solid-mode-zpaq-6.00-source-v1.zpaq` were created with the official ZPAQ 6.00
Windows executable from Matt Mahoney's [`zpaq600.zip`](https://www.mattmahoney.net/dc/zpaq600.zip)
distribution. The package identifies the executable as zpaq v6.00 and its
paired library source as libzpaq 6.00a. Each archive contains repeated named
segments in separate blocks, created with method 4; the first uses `-tiny`,
the second `-solid`. The 6.00 extractor returned the latest `input-v2` payload
for each repeated path. Its `-version 1` extraction returned the original
`input-v1/alpha.txt`; Peare's public ABI exposes both the old and current
payloads. SHA-256:

- `tiny-mode-zpaq-6.00-source-v1.zpaq`: `A76C16F22BC485F3597E2ECB36D4AEE90154431F0CA157054AAB1632CE5BCF61`
- `solid-mode-zpaq-6.00-source-v1.zpaq`: `785707B4E3C9CD96BCB271BD41AD812FC669EADFBCB08C93B24CADEC90B5F80A`

`journal-two-updates-zpaq-6.00-official-v1.zpaq` was created with the same
official ZPAQ 6.00 executable and project-owned inputs. Its first update adds
`input-v1/alpha.txt`; the second replaces it with `input-v2/alpha.txt` and adds
`input-v2/beta.txt`. ZPAQ 6.00 listed both revisions and extracted the latest
files. Peare's public ABI verifies the latest payloads and the retained older
alpha revision. Archive SHA-256:
`399EFA4FB0FB1D3B9847BD2CADF2954DDE81BFC6C62BCA4B7786EB19008FFA43`.

`stream-jdc-lookalike-zpaq-6.00-v1.zpaq` was created by the official ZPAQ 6.00
writer in `-streaming -method 4` mode from project-owned `alpha.txt`, renamed
to `jDC20261206112233d0000000001`. Although the filename resembles a journal
block, its ordinary streaming comment does not contain the JIDAC marker. The
official `list` and `extract` commands recognize it as a regular file; Peare's
public ABI returns the same name and exact payload. SHA-256:
`7092A57712F7F7BCB66CE2CB51C31B5D6E40CE75C0FAE2C8AB0BD0AB604B5167`.

`vm-branch-offset-limits.zpaq` was created with the official ZPAQ 7.15
development writer from project-owned `input-v1/alpha.txt` using
`../configs/vm-branch-offset-limits.cfg`. The HCOMP listing confirms a short
relative `JF +127`, the largest positive signed-byte offset. The official
extractor's `-test` check passed, and Peare's public ABI checks the exact
payload. The negative `-128` boundary is not covered by this fixture. Archive
SHA-256: `B0FC9787A65B007800CE38C808B139D10233C6DE5FF92A6150FE2673B0DC2875`.

No ZPAQ source code or library is used by Peare. The downloaded executable is
an external fixture-generation and comparison tool only and is not included.
