# .NET RESX

Peare lists `data` and `metadata` entries from versioned XML resource files.
It preserves declared CLR type names and exposes type-converted text, decoded
byte-array data, and serialized object payloads as raw bytes. It never loads a
declared CLR type or deserializes BinaryFormatter or SOAP payloads.

When a RESX is opened directly from disk, a `ResXFileRef` is read as raw file
content relative to the RESX directory (or from its absolute path). The linked
file is marked as an embedded resource, so Peare can dispatch it to another
reader. Missing references and references from RESX files nested inside another
container remain visible as unresolved reference text because the external file
is not available through that nested source.

The public ABI test covers a type-converted `System.Drawing.Point`, a linked
ICO file, exact linked payload bytes, and a missing linked file. Fixture
provenance is recorded in
[the RESX fixture README](../../tests/formats/resx/fixtures/README.md).
