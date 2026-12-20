# ProDOS Fixtures

All images were created by the independent CiderPress II 1.2.0 CLI (Apache-2.0)
from project-owned inputs. No third-party or restricted payloads are included.
The source files and settings were:

- blocks.po: create a 512 KiB ProDOS image; add src/writer/formats/DiskImageWriter.cpp,
  rename it LARGE.TXT; add the existing AppleSingle v2 fixture, which imports
  its data and resource forks, and rename the resulting file FORK; create
  NESTED/DEEP and add docs/development/ADDING_OPENER.md and the ROMFS README.
- sectors.do: create a 140 KiB ProDOS image, add the AppleSingle v2 fixture
  and ROMFS README, create an unformatted 140 KiB DOS-order image, then copy
  all blocks into it with CiderPress II copy-blocks.
- nested.zip: create a ZIP with CiderPress II and add blocks.po as its only
  member.

The .po image uses ProDOS block order; the .do image uses DOS 3.3 sector order.
The fixtures are independent formatter output, not Peare output or bytes
assembled by test code. SHA-256 values are checked against the source files
and the existing AppleSingle fixture.
