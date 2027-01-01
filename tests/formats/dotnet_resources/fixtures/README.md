# .NET binary resource fixture

`Standard.resources` was generated with the .NET 10.0.12
`System.Resources.ResourceWriter` from a PowerShell session. It contains a
string, every standard primitive resource type, a byte array, and a stream.

`UserType.resources` was generated with the .NET Framework 4 `ResourceWriter`
from Windows PowerShell 5.1. It contains a serializable test class defined in
that PowerShell session. The fixture checks that the serialized payload is
exposed as bytes without loading or deserializing the class.

`PeResource.resources.dll` was linked with the Microsoft C# compiler and the
Windows SDK resource compiler. Its named `RCDATA` PE resource contains the
independent `Standard.resources` sample and verifies nested resource dispatch.

`PeManagedResourceFixture.dll` was built with the Microsoft .NET SDK 10.0.401
compiler. Its CLR `ManifestResource` named `PeareManagedSample.resources`
embeds `Standard.resources` unchanged and verifies CLR manifest-resource
dispatch into the binary resource reader.

Both files were written by Microsoft's independent ResourceWriter API. Peare
did not create or alter either binary sample.
