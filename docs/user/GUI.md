# GUI usage

## Common tasks

| Task | Command |
|---|---|
| Browse a local folder | **File > Open folder** |
| Open an archive or disk image | **File > Open file** |
| Preview a selected file | **Preview** or **F3** |
| Open a nested container | Expand its tree node or open it in Details |
| Extract original files | **Extract** or **Alt+E** |
| Search names or contents | **Find files** or **Alt+F7** |
| Create an archive or disk image | **Create archive** |
| Add files to an open writable container | **Add to archive** |
| Rename, replace, or delete an entry | Select the entry and use its context menu |

The [README tour](../../README.md) shows the current Windows interface.
Format support and available write operations depend on the selected target.

## Opening files and folders

Use **File > Open file** to open a local file.
Peare detects containers from their contents, not from the file extension.
You can preview unsupported files when Qt can read them as images.

Drop files onto an open local folder to copy them there. Drop files while a
container with Writer support is open to add them to that container.
Peare does not overwrite existing files during a folder drop.
In other contexts, dropping one file opens it or shows its image preview.

Use **File > Open folder** to browse a local directory in the same tree and Details views. Directories are loaded as they are expanded. Double-click a file to open it as a Peare module or image preview.

Local folder enumeration and file descriptions run in a worker thread.
The browser adds rows in small batches while the window continues to process events.
**Cancel** stops loading. Published rows remain visible with **Stopped**, not a complete item count.
Use **Retry** or **Refresh** to load that location again.
A cancelled system request can finish in the background. Its result cannot replace a different source.

Use **View > Refresh** or **F5** to reload the current source.
Refresh retains the browsing history, expanded branches, and existing selections.
In Details view, it also retains the current folder, filter, and scroll position when these remain available.
Refreshing a browser selection does not request its preview.
Refresh is unavailable during extraction and archive testing.
If a local folder disappears or becomes unreadable, Peare shows the system error instead of an empty listing.
Creation commands are disabled for that unavailable location.
Select **Retry** in the error pane, or use Refresh, after access returns.

For supported containers, the Opener builds the tree:

```text
file
└── resource type/folder
    └── resource
```

Each resource preserves its identifier, language, codepage when known, offset, size, and platform.

Source opening, nested opening, and Writer capability checks run in background tasks.
The status bar identifies the current task. Cancel discards its result.
An active ABI call can finish in the background; Cancel does not interrupt that call.
Changing the source or view also discards results from the previous task.
Cancelling a nested opening keeps the parent source available.
Retry reopens the failed scope, including a collapsed node after a view change.
Nested tasks use independent sessions and check the source size, modification time, and member metadata.
These checks are not cryptographic integrity checks or snapshots of related source parts.

Container listings and large Details views are built in batches.
**Cancel** stops the current listing or Details preparation and marks the partial view **Stopped**.
Use Refresh to load the complete view again.
Cancellation takes effect between Reader queries. An active Reader operation must return first.

File-opening failures appear in the preview pane, not in a blocking message box.
An unreadable container listing shows **Unavailable** instead of zero items.
If enumeration fails after some entries were read, those entries remain visible with **Incomplete listing**.
The preview and status tooltip retain the error details.
Reopening a readable source clears the listing error.
Only a successful empty container listing shows **0 items**.
Empty 7z archives without a next header also support adding files and the normal Writer operations.
The GUI retains up to 1,000 error details and reports the additional error count.

## Find files

Use **Tools > Find files**, the toolbar command, or **Alt+F7**.
Search the current folder or the entire open source.
The source can be a local folder, archive, disk image, or executable-resource tree.

- File names accept `*` and `?`. Separate multiple masks with semicolons.
  A name without wildcards matches part of the file name.
- Leave **Containing** empty to search names only. Otherwise, both fields must match.
- Content search supports UTF-8, UTF-16LE, UTF-16BE, Latin-1, and hexadecimal byte pairs.
  **Match case** applies to names and text. Hexadecimal search always matches exact bytes.
- **Subfolders** controls folder recursion. **Inside nested containers** also opens contained formats by content.
  These options are independent. An explicitly selected nested scope is opened even when nested search is off.

The search uses a separate Opener session in a worker thread.
You can continue browsing while it runs. Name search uses resource metadata;
the search itself does not request payload bytes. Format detection can still read source data.
Content search reads chunks without exporting files or mounting images.
The progress counter measures content bytes, not total operating-system I/O.

Results show the full resource path and indexed size. Content results show the first matching character position or byte offset, starting at zero.
Double-click a result or select **Go to file** to select it in the browser.
This does not request its preview. **F3** remains a separate command.

**Stop** cancels between reads and container operations. A running ABI operation must return before cancellation completes.
Closing a running search requests cancellation and closes the window after the worker stops.
Partial results remain marked **Stopped**. Read and nested-open failures appear in **Errors**.
Local symbolic links and junctions are skipped and counted.
Unrecognized local files can match names or raw content, but cannot be searched as containers.
Search reuses the current source credentials. Other encrypted containers report credential errors instead of opening password dialogs in the worker.

Search retains up to 10,000 matching items and displays up to 1,000 error details.
The error count includes errors beyond that display limit.
Nested traversal stops at depth 32 and reports the affected path.
These limits produce a visible limit or error state, not a complete-success claim.

## Preview

Selecting a resource shows its metadata. It does not decode a file entry or
read its full payload just to update the preview pane. Use **Preview** to decode
the selected file entry explicitly. **F3** runs the same command.
An explicit preview opens the preview pane if it is hidden.
Selection alone does not open that pane.
Opening an archive with one file also keeps that entry metadata-only.
Local file selection also shows metadata without reading the payload.
An explicit local preview keeps the current folder open and uses the same
image, text, and font views as container resources. The preview limit is 16 MiB.

The preview header identifies the selection. Metadata below it lists its type,
size, and available fields without repeating the header. Multiple selections
show counts by type. File entries do not show resource-only address or code-page fields.
Selecting a folder does not decode its payload or calculate its recursive size.
Decoded resource text remains unchanged and uses horizontal scrolling for long lines.

- PNG through `peare_decode_images()`.
- UTF-8 TXT through `peare_decode_texts()`.
- Metadata through `peare_get_info()`.
- Font rendering through `peare_font_render()`.

When no decoder produces a valid result, the GUI displays a hexadecimal dump of the original payload up to 1 MiB. Larger payloads show a warning instead of allocating a large hex view. Payloads over 16 MiB are not decoded for preview and show a size warning. These limits do not prevent exporting the original resource.

Selecting a nested container shows its indexed name and size without opening or
reading its payload. Expand it in Tree view or navigate into it in Details view
to open it and enumerate its contents on demand. Selecting or browsing a nested
disk image does not mount it in the operating system.

## Images

Images are displayed as PNG. Standalone image files can also be previewed without being recognized as containers. A resource may produce multiple images, for example:

- OS/2 bitmap arrays.
- Group icons or cursors.
- Pointer arrays.

Image previews provide Fit, Actual size, zoom percentage, and zoom buttons.
Ctrl+mouse wheel changes the zoom. Drag the image to pan when it is larger
than the viewport. Transparent pixels use a checkerboard background.
Fit does not enlarge small images. These controls do not change the payload
or exported image. Image and Metadata tabs separate pixels from decoded text.

For a standalone ICO or another multi-image payload, the image selector lists
every decoded image and its dimensions. The initial selection is the largest image.
Changing the selection preserves the current zoom mode.
**All images** shows the decoded images together, with their dimensions.
Activate a thumbnail to inspect that image with the current zoom controls.

A standalone image uses the full preview workspace. Opening a container or
folder restores the browser panels without changing their saved preferences.

## Text

Menus, dialogs, string tables, message tables, and other textual representations are displayed as UTF-8.

## Font

For a recognized font, the GUI displays:

- Text information.
- A sample sentence at 1x, 2x, 3x, and 4x.
- A glyph map built by the GUI.

The **Text sample**, **Glyph map**, and **Metadata** tabs keep these views separate.
**All sizes** shows the four rendered sentences together. A common fit factor
preserves their relative sizes and keeps each sentence inside the preview.
Use **Single size** to select one rendering with Fit, Actual size, zoom, or pan.
Each glyph cell includes its complete Unicode value or glyph index.

The GUI gets font mappings and glyph counts through the Decoder ABI.
It renders one cell for each glyph when the font supports glyph-index rendering.
This includes glyphs that do not have a Unicode mapping.

## Group icon and group cursor

The group resource has a text view without line wrapping.
The view fills the preview width and scrolls horizontally for longer lines.
The GUI resolves child-image identifiers through the Opener and displays the
PNG files produced by the Decoder. Each grid thumbnail shows its dimensions.
Click a thumbnail to inspect the image with zoom and pan controls.

## Exports

### Original

Use **Extract** to export selected files or folders. With no selection, it
exports the listed items in the current folder. The extraction dialog selects
the destination, folder structure, and existing-file policy. The default keeps
both files with different names. Other choices skip or replace existing files.

Peare reads and writes in chunks, shows progress, and lets you cancel. Each file
is staged before publication. Cancelling an unfinished replacement preserves the
previous file. Completed files remain in the destination. A result list reports
extracted, skipped, failed, and cancelled items.

Selected extraction uses a worker with independent Opener sessions.
It does not expand the visible browser tree or replace the current preview.
The progress window remains responsive during reads. Cancellation waits for the current ABI operation to return.
Source credentials stay in memory; the worker does not open credential dialogs.

The worker checks the source file size and modification time recorded when the browser opened it.
It also checks the selected entries' identifiers, types, languages, and sizes after reopening their container chains.
It repeats the source metadata check before each file commit.
A detected change stops extraction and preserves an unfinished replacement's previous contents.
These metadata checks are not a cryptographic integrity check or a snapshot of related source parts.

Extraction rejects output paths that match the source or related physical
inputs reported by the Opener. These inputs include archive volumes, disk
extents, and external backup data. This protection also applies to creation
destinations while the source is open.

Read failures preserve an existing destination file, including failures before an empty-file replacement.
An unavailable directory keeps its error and remains available for another open attempt.
Its status reads **Unavailable**, not **0 items**. Extraction reports the directory error instead of success.

Extracting a selected nested container copies its original bytes. It does not
open that container, launch the extracted file, or mount a virtual disk.
Selected folders include their descendants and empty folders. Overlapping
folder and child selections are extracted once. Peare resolves the selected
destination folder first. It rejects file links and linked folders encountered
inside that output tree.
Peare keeps an extension from the resource identifier when one exists.
Otherwise, it uses the resource type or payload signature to select an extension.
The context menu uses the same rule.

The context menu reuses the toolbar and menu actions for the current selection.
For an existing selection, opening it does not reopen resources or request new conversions.
Multiple selections expose only supported batch commands.
Decoded standalone resources do not receive archive-only commands.
Add and creation commands require a destination that the source Writer can address.
An unrelated nested location cannot silently redirect a write to the parent archive root.

The destination field provides the ten most recently accepted folders.
Relative destinations are resolved beside the source archive, not against the application working directory.
The dialog shows the resolved path. It blocks empty paths, file targets, and parents that Qt reports as not writable.
Actual write failures still appear in the results.
The default conflict policy remains **Keep both files**; destination history does not enable replacement.

Choose **Ask for each file** to decide when a destination file already exists.
The dialog shows the path, both sizes, and the existing file's modification time.
Choose **Keep both**, **Skip**, or **Replace**.
**Apply to remaining conflicts** keeps that choice for this extraction only.
Enter chooses Skip. Escape or Cancel stops extraction; files already completed remain.
Cancelling from the progress window also closes an active conflict dialog.
If the destination changes while the dialog is open, extraction reports an error instead of replacing that file.
Directories, links, and source files are rejected before any replacement choice is offered.
Output directories and protected sources are checked again before publication.
These checks do not provide a filesystem snapshot or eliminate all external races.

Extraction results appear in a separate, non-modal window.
The browser selection and preview remain available.
The table shows each output path relative to the destination, its status, and any error.
Path tooltips retain the absolute path. Use the filter to show only failures or skipped files.
**Copy report** copies the complete report, not just the filtered rows.
**Open destination** opens the output folder only when you select that command.

Use **Test archive** to read each top-level resource and check that it can be
read. It does not recursively test unopened nested containers, extract files,
or modify the archive.
The command uses a separate Opener session in a worker thread.
The window continues to process events during reads. **Cancel** requests a stop between ABI operations.
A running read must return before the command stops. Cancellation does not report a successful test.
The command reuses the open source credentials and does not open credential dialogs in the worker.

### Converted

**Resource > Export converted** exports PNG or TXT files produced by the Decoder.
This command also works for standalone decoded images.
Zoom and image selection do not change the exported pixels.
For a multi-image result, the GUI exports every image as a numbered file.
Each output file uses a staged write. A write failure preserves an existing file.
Converted exports cannot replace the selected local source or a known physical
input of the open container. Peare checks the destination before writing and
before publication. Output links are not followed.

### All leaves

Use **Resource > Export nested resources** to export leaf resources under the selected tree item or Details location.
This command includes resources inside unopened nested containers.
It preserves the resource hierarchy and available filename extensions.
At the source root, the worker enumerates the Reader independently of the browser list.
A stopped browser listing does not limit that root export to the rows already shown.
Resource sections with indexed children become output folders, not files that block those children.
Existing files receive different names. Existing directories and output links are not replaced.

The export uses a worker with independent Opener sessions.
It does not expand the browser tree or replace its preview.
Peare streams each leaf to a staged file. Cancellation waits for the current ABI operation to return.
An unfinished file is discarded on failure or cancellation. Completed files remain available.
The result window lists each output and error.

Nested-open failures and depth-limit errors remain visible.
An unopenable nested container is not silently replaced with a successful copy of its original file.
Use **Extract** to copy that original file instead.
The worker reuses captured credentials and does not open password dialogs.
Source metadata checks also apply to recursive exports.

## Editing open containers

Use **File > Create archive...** to open the creation dialog.
Selected local files and folders appear in its input list. Add or remove items in that list,
and edit their names in the archive. Choose a format, variant, optional filesystem,
and destination. PeareWriter provides these choices.
The folder control is enabled when the selected format supports directory inputs.
Folders include their contents and empty subfolders. Peare rejects links rather than following them.
The destination cannot be inside an input folder.
For formats with encrypted creation, select **Encrypt archive** and enter the password twice.
The dialog shows the encryption method reported by PeareWriter.
Currently, 7z creation encrypts both file data and entry names with AES-256.
Passwords are masked unless **Show password** is selected. Peare does not save them in settings.
The new archive opens with the same credentials after creation.
Changing to a format without encrypted creation clears the password fields but retains the encryption request.
Creation remains blocked until you select a supported format or explicitly clear **Encrypt archive**.
Changing the format preserves the destination folder and base name.
An explicit filename extension is retained; a name without an extension receives the selected format's default extension.
Leave the input list empty to create an empty archive or disk image when the Writer permits it.
The dialog marks this operation **Empty output**. Flat streams and Intel HEX still require an input file.
An empty uncompressed TAR requires the `.tar` extension because it has no identifying member header.
For other empty TAR variants, the dialog reports accepted filename endings when a name hint is required.
Alternative endings such as `.tbz2`, `.tar.bz2`, `.txz`, and `.tar.xz` are accepted for their respective formats.
Creation is disabled for required missing inputs, unreadable files, invalid destinations,
and destinations that match an input or the open source file. Unsupported characters also disable creation.
The selected destination folder must exist. Existing outputs require replacement confirmation.
Cancel closes the dialog before writing. Creation and addition run in independent workers.
Progress identifies the scan, current input, and finalization.
During scanning or addition, **Cancel** requests a stop after the current entry operation returns.
Cancellation aborts staged changes and preserves the previous destination.
The finalization step disables Cancel because backend encoding and publication are not interruptible.
Use **Resource > Add to archive...** to add files to the open container when its
Writer backend supports the operation.
Use **Resource > Add folder to archive...**, or the Add toolbar menu, to add a folder and its contents.
New archive entries use their source filenames unless edited in the creation dialog.
Drop files or folders on an archive folder to add them there.
Drop them on an entry to add them to that entry's parent folder.
In local folder mode, dropping files copies them; recursive folder copying is not available.

Use **Edit > New folder** or **Edit > New file** to create entries when the
Writer reports those operations. Select an entry and use **Rename**, **Delete**,
or **Replace file** when the Writer reports those operations. The same commands
are available in the context menu. ZIP, TAR, and supported FAT targets
expose these operations.
Archive entry creation, rename, replacement, and deletion run in a worker with
an independent Writer handle. The progress window keeps the GUI responsive.
These transactions have no cancellation control because their backends do not
provide an interruptible update operation. Failed updates abort staged changes
and reopen the previous source. Icon updates pause while reader sessions close.
The GUI reads operation support from the Writer ABI. Disk images with multiple
FAT volumes prompt for the target volume before an update.

ZIP updates preserve untouched compressed members and their methods.
New ZIPs offer the compression methods reported by the Writer format and variant queries.
TAR updates keep existing entries and support create, replace, rename, and
delete operations for USTAR entries.
FAT12, FAT16, and FAT32 images support file and directory creation, replacement,
rename, and deletion with UTF-8 long names. FAT writes use a staged copy of the
full image. The generic add-files command can also create standalone FAT12,
FAT16, and FAT32 images. It can create fixed or dynamic VHD and VHDX disks, and
monolithic sparse VMDK disks. Select FAT12, FAT16, or FAT32 for each new disk.

Supported FAT targets include standalone images and single-FAT-partition MBR
disks. They also include fixed VHD, standalone dynamic VHD Type 3, and fixed or
dynamic VHDX.
Supported VMDK targets include standalone monolithicSparse and monolithicFlat.
They also include standalone streamOptimized and split twoGbMaxExtentSparse
and twoGbMaxExtentFlat disks. Sparse updates require valid redundant grain
metadata.
The Writer converts a streamOptimized disk to monolithicSparse during an update.

The Writer does not support parented disks, VMFS or device-backed extents, or
compressed VMDK layouts other than streamOptimized. It does not support VHD or
VHDX differencing disks, extended MBR partitions, VDI, or QCOW.
Multi-disk ZIP and unsupported TAR variants are not supported.

## Local folder operations

When you browse a local folder, **Edit** and the context menu can create folders,
empty files, symbolic links, and Windows junctions. They can also rename and
delete items. These actions change the file system at once.
They are available only in folder mode. They do not change open archives.
Deleting a directory also deletes its contents.
Deleting a symbolic link or junction does not follow its target.

## Layout

The main toolbar groups archive actions and uses green icons that match Peare's
file-type icon family. **Extract** keeps a stable command label. In Details
view, navigation controls and the editable location path span the workspace
above the item list and preview. The status bar shows the item count for the
current location and the selected items' combined indexed size. The source bar
shows the open file or folder and its detected container format.

Toolbar and navigation icons use artwork derived from the maintainer's
association-icon family. The association settings use the original category ICO
files. File-list icons use the platform's associated icons, with an in-memory
cache. These lookups do not change system associations.

Executable list entries also use icons embedded in the executable itself.
Peare reads Windows `RT_GROUP_ICON` or OS/2 `RT_POINTER` resources through its
Opener and Decoder, both in local folders and inside containers.
These icon lookups read executable resources without publishing its contents
in the browser, exporting temporary files, launching it, or requesting its preview.
They are separate from metadata-only selection and can perform source reads.
The per-executable cache is distinct from the extension-icon cache.
The platform's generic icon remains only when no embedded icon can be decoded.

Resource and folder icons use the sources and identifiers in `Settings.ini`,
including the default Windows DLL sources. Peare loads these sources in the
background through the Opener and Decoder. Windows sources use `RT_GROUP_ICON`;
OS/2 sources use `RT_POINTER`. Each source and decoded identifier has a cache
during loading. Original icons in previewed files remain unchanged.

Details view shows the tree and file list together. **View > Tree pane** or the
folder button beside the navigation controls shows or hides the tree. The
separate Tree view remains available from the View menu.

Peare saves the window layout, panel visibility, column order, column widths,
and sorting when you close the window. These preferences use the `GUI` group
in the existing `Settings.ini` file. Type, Size, and Offset columns can be
resized; the Name column fills the remaining space.

Use Ctrl-click or Shift-click for multiple selection. **Edit > Select all** and
**Edit > Invert selection** operate on the active view. Rename, Replace, and
Preview require one item. Batch Delete is available for entries in the same
root archive when its Writer supports deletion. It uses one confirmed Writer
transaction. Local-folder batch deletion is not available.

The item list has more space than the preview by default. Click a column header
to sort the current folder. Size and offset columns use numeric values.
Folders stay above files in both sort directions.

The name filter applies only to entries already listed in the current folder.
It ignores letter case and does not read payloads or open nested containers.
The status bar shows the number of matching entries. Changing folders clears
the filter. **Ctrl+F** selects the filter; **Ctrl+L** selects the location path.
The toolbar preview toggle and **Alt+P** show or hide the preview pane.

**Alt+E** opens Extract for an open container. **Alt+D** opens the Edit menu.
Alt+E also works when the main toolbar is hidden.
**Alt+F7** opens file search. **Ctrl+A** selects text when an input field has
focus; it does not change the file selection.

Back and Forward restore the source, selection, current item, name filter,
and list position. Up selects the folder you left in its parent.
At the source root, Up opens the containing local folder and selects the source.
Backspace opens the parent when the Details list has focus.
Backspace retains its editing function in the address and filter fields.
The address field also accepts empty folders that are already loaded.
An absolute local path opens that file or folder. Quoted paths are accepted.
Navigation history exists only in memory. Its credentials are not saved in
workspace settings.

The menus beside Back and Forward select a recorded location directly.
A history jump loads the selected source without reopening intermediate sources.
**Clear navigation history** clears both directions without closing the current source.
The menu beside Up lists indexed ancestor folders and containing local folders.
Choosing an ancestor selects the folder or source you left in the destination.
Long menu labels have tooltips with the complete paths.

The Type column describes the item, not its parent container. For unopened file
entries, the label comes from the filename. For opened nested containers, it
shows the format detected by the Opener. Resource records retain their own
resource type. Long preview titles are shortened in the middle; their tooltips
show the complete title. This does not shorten the preview text.

Use **View > Navigation pane** to show or hide the item list. The location bar
remains available. Use **View > Preview pane** to show or hide the preview. Drag
the divider to resize the list and preview.

## File associations

Use **Settings > File associations...** to manage extensions by category.
On Linux, Peare sets selected MIME types as per-user defaults. Clearing a type
restores its previous default when one was saved. Peare does not change the
**Added Associations** list.

On macOS, Peare sets selected default handlers. Clearing a type restores its
previous handler when one was saved.

On Windows, Peare registers the selected types and opens Windows Settings.
Confirm each default there. Windows does not allow apps to change defaults
directly. Peare does not edit **Open with** lists.

On Android, open files with Peare from the system file picker. Android does not
provide an API for Peare to assign file defaults from this menu.

## Native application menu

Peare uses a Qt Widgets menu bar inside the main window on every platform. It
keeps the same action hierarchy on desktop and Android, where Qt does not expose
the widget menu bar through the native options-menu backend.
