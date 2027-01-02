# SIMATIC WinCC Classic Projects

Peare opens a local WinCC Classic project from its `.MCP` file. The project
directory is browsed read-only and lazily: directories are enumerated when
opened, and file payloads remain on demand. Symlinks and paths resolving outside
the project root are ignored. A nested `.MCP` is recognized only when its
content has a valid OLE Compound File structure; Peare exposes its stored
streams through the existing OLE reader.

Project databases and engineering assets, including `.MDF`, `.LDF`, `.DCF`,
`GraCS`, and `CommonArchiving`, are listed as opaque files. Peare does not
interpret SQL Server databases, execute projects, or validate runtime behavior.

## Evidence and scope

Two Siemens-hosted sample packages were inspected and exercised through the
public C ABI:

| Version evidence | Official package | SHA-256 |
| --- | --- | --- |
| WinCC V8.0 demo project | [ZIP](https://slc-di-cs-css-prod.oss-cn-beijing.aliyuncs.com/downloadcenterproduction/topicportal_article/2025111161732234822_f7a38fdfe92e46f0b119bb91c9200248.zip) | `BB92419C17D85160CA87DF346B02A45ACF3B0BA18B0964251FC8675DB728A2E0` |
| WinCC V8.1 project template | [7z](https://slc-di-cs-css-prod.oss-cn-beijing.aliyuncs.com/downloadcenterproduction/topicportal_article/20265116163519649_WinCCV81_ProjectTemplate%201.7z) | `9289F5EBADC4E477D63C89ECE4782CC67F41E3D34D4D6D116768EC9DBA6079B6` |

The packages are kept outside Git because redistribution rights are not
established. Tests use `PEARE_WINCC_PROJECT_SAMPLE` for an extracted `.MCP`,
`PEARE_WINCC_PROJECT_PAYLOAD` for an authentic project file, and
`PEARE_WINCC_PROJECT_ARCHIVE` for a source package. Without these local files,
the corresponding authentic-sample ABI tests skip. Malformed and truncated MCP
tests run independently.

The validated version evidence is limited to V8.0 and V8.1. Older and newer
versions, alternate project layouts, and database interpretation are not
claimed as supported by this evidence.
