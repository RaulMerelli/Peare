# TIA Portal Projects

Peare recognizes a TIA Portal V17 project from its `.ap17` descriptor. The
descriptor must be XML with a `Data` root, `Type="Project"`, a project name,
and a `ProjectCompatibilityVersion` whose major version matches the suffix.
The associated project folder is exposed as a read-only tree. Directories are
listed when opened; file payloads are read on demand. Symlinks and paths that
resolve outside the project folder are ignored.

The V17 ABI test uses the public `FactoryIO_Template_S7-1500_V15_V17` project
from [marwen-dhifi/Automotive-Production-Line-Digital-Twin-TIA-Portal-FactoryIO](https://github.com/marwen-dhifi/Automotive-Production-Line-Digital-Twin-TIA-Portal-FactoryIO),
revision `6f1f7a5ff30f7ac52a153a2ebd410c1c03897217`. Its repository has no
declared license, so the sample remains local under `tmp/tia-sample-v17` and is
not included in Git. The test compares every listed file path, size, and
available payload hash through the public ABI. CI without that local sample
skips the real-project comparison. Malformed and suffix/version mismatch cases
are tested separately.

Only `.ap17` has been validated against a real project sample. Siemens documents
the `.ap[version number]` naming family, but other versions are not claimed as
verified here. Compressed `.zapXX` project archives, multiuser `.alsXX`
projects, PLC logic validation, and project execution are outside this module's
support claim. A `.zapXX` may still be opened as a generic ZIP archive.

References:

- [Siemens: Opening projects](https://docs.tia.siemens.cloud/r/en-us/v21/editing-projects/creating-and-managing-projects/opening-projects)
- [Siemens: Opening and closing a reference project](https://docs.tia.siemens.cloud/r/en-us/v21/editing-projects/using-reference-projects/opening-and-closing-a-reference-project)
