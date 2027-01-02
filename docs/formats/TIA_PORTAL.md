# TIA Portal Projects

Peare recognizes TIA Portal V17 (`.ap17`) and V21 (`.ap21`) project descriptors.
The descriptor must be XML with a `Data` root, `Type="Project"`, a project
name, and a `ProjectCompatibilityVersion` that matches its version suffix.
Suffixes with a minor release, such as `.ap15_1` and `.ap21_1`, are parsed and
checked against both version components. The project folder is exposed as a
read-only tree. Directories are listed when opened; file payloads are read on
demand. Symlinks and paths that resolve outside the project folder are ignored.

The V17 ABI test uses the public `FactoryIO_Template_S7-1500_V15_V17` project
from [marwen-dhifi/Automotive-Production-Line-Digital-Twin-TIA-Portal-FactoryIO](https://github.com/marwen-dhifi/Automotive-Production-Line-Digital-Twin-TIA-Portal-FactoryIO),
revision `6f1f7a5ff30f7ac52a153a2ebd410c1c03897217`. Its repository has no
declared license, so the sample remains local under `tmp/tia-sample-v17` and is
not included in Git. The test compares every listed file path, size, and
available payload hash through the public ABI. CI without that local sample
skips the real-project comparison. The V21 ABI test uses the educational
project from [patriknike-dot/tia-portal-fbd-training-examples](https://github.com/patriknike-dot/tia-portal-fbd-training-examples),
whose repository declares the MIT license. The extracted project files are
committed under `tests/formats/tia/fixtures/v21`; their source and hashes are
recorded in the fixture README. Malformed and suffix/version mismatch cases
are tested separately.

Only `.ap17` and `.ap21` have been validated against real project samples.
Siemens documents `.ap15_1` and `.ap21_1` suffixes, and the parser checks their
major and minor components, but no real project sample for either minor-release
suffix is included or claimed as validated. Compressed `.zapXX` project
archives, multiuser `.alsXX` projects, PLC logic validation, and project
execution are outside this module's support claim. A `.zapXX` may still be
opened as a generic ZIP archive.

References:

- [Siemens: Opening projects](https://docs.tia.siemens.cloud/r/en-us/v21/editing-projects/creating-and-managing-projects/opening-projects)
- [Siemens V21.1: Opening projects](https://docs.tia.siemens.cloud/r/en-us/v21.1/editing-projects/creating-and-managing-projects/opening-projects)
- [Siemens V21.1: Compatibility between TIA Portal versions](https://docs.tia.siemens.cloud/r/en-us/v21.1/editing-projects/compatibility-of-projects/compatibility-between-tia-portal-versions)
- [Siemens: Opening and closing a reference project](https://docs.tia.siemens.cloud/r/en-us/v21/editing-projects/using-reference-projects/opening-and-closing-a-reference-project)
