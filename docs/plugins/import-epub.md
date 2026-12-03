# ImportEPUB

In 3.0.11, a new profile converts star separators to subtitles, creates a metadata title block when needed, uses consistent image names and a separate cover name, and numbers notes in reading order. Explicit saved choices and batch switches override these defaults. The importer supports direct-child CSS selectors and uses a 70% threshold for Russian or English when the body sample is sufficient.

`ImportEPUB.dll` imports EPUB into the FBE FB2 DOM. `ImportEPUBBatch.exe` provides single-file and corpus EPUB-to-FB2 conversion. Build with `tools/build/build.ps1`: plug-in DLLs are under `out/Release/Plugins`; batch executables use the configured batch-output directory.

Import logs are written next to the source EPUB. The first uses
`book.ImportEPUB.log`; if that name exists, a new numbered name such as
`book.1.ImportEPUB.log` is used without replacing an earlier log. This also
applies to automatically written error or warning logs.

## Import capabilities

The importer reads EPUB 2/3 containers, OPF metadata/manifest/spine, `nav.xhtml` and NCX, then imports XHTML in spine order. It transfers document metadata, authors/translators, series, identifiers, cover and images, sections, links/anchors, notes, tables, lists, figures, code and common semantic markup. It also normalizes language and common encoding/typography defects, skips hidden or service pages when selected, and validates the resulting FB2.

The settings dialog controls content/structure, images and SVG, links and notes, cleanup/filtering, validation and logging. Diagnostic output reports missing binaries, unresolved notes, duplicate IDs and suspicious external links.

### Notes, resources and section integrity

Note targets and ordinary anchors are indexed by canonical XHTML path plus the
original, case-sensitive fragment. Manifest binary IDs and source anchors are
reserved in one global namespace before rendering; subsequently discovered
resources use the same allocator. Equal IDs in different documents and IDs which
normalize to the same spelling remain distinct. Forward references are resolved
against that index.

Explicit EPUB/DPUB note semantics are supported on paragraphs, list items and
containers. For unmarked EPUB 2/3 content, a short numeric marker can identify a
note when its target has a suitable paragraph/list/container shape and is in a
separate non-spine document, a `notes`/`footnotes`/`endnotes`/`links` document, or
has a matching backlink or superscript reference. The filename alone is not
sufficient: ordinary heading links remain ordinary links. References lacking
these signals remain ordinary links; ambiguous unmarked markup still requires
verification against the source book.

Markers `*`, `**`, `***`, single Latin/Cyrillic letters, daggers and double
daggers are also recognized when a notes document, semantic note container or
matching backlink supplies additional evidence. A marker alone never moves
ordinary navigation text into notes.

Only collected note subtrees are removed from the main text. A chapter with an
inline note retains its other text; a document is omitted from the main body
only when it contains no remaining substantive content. Notes can contain
multiple paragraphs, inline formatting, lists and images. Unresolved note
references retain a visible marker and produce a warning with the source and
target; there is no fabricated note text.

An anchor inside the first paragraph of a note list item selects the entire
`li`, including subsequent paragraphs and images. The same rule applies to
semantic `div`, `section` and `aside` note containers. Selection is shared by
inventory, extraction and removal from the main body; neighboring notes are
kept separate. Backlinks follow the existing removal option. When only a
paragraph is reliably identified and adjacent unmarked paragraphs could be
continuations, the importer warns about limited boundary recognition and
does not absorb the ambiguous text. Source verification remains necessary.

For a note-bearing XHTML outside `spine`, the importer also checks what remains
after extracting the selected note subtrees. Meaningful residual text is
preserved in a separate main-body section after the spine chapters. The warning
records the source XHTML path. Any section title comes from the source content.
Existing inline
formatting, links and supported images follow the normal conversion rules.
Forward references to these residual anchors are resolved before rendering.
Only note-bearing documents are eligible; unrelated XHTML outside `spine` is
not imported. For a document already in `spine`, its remainder stays at its
original reading position and no additional recovery copy is made.

The residual audit excludes extracted notes and deliberately filtered content
(such as hidden nodes, scripts/styles and optionally removed backlinks). It
counts substantive text nodes and image fragments, verifies the retained text
in source order and the number of required image references, and reports
`Residual note fragments: found=... recovered=...
unaccounted=...` in the import log. A failed recovery or text-integrity check
stops the conversion, including an unavailable residual image that was not
excluded by the image/SVG options. XML/XSD and internal-link checks still apply to the final
book. `--no-notes` disables both extraction and recovery from non-spine note
documents; the original spine content still follows the selected options.

Note-root identification uses a lazy forward index of DOM elements instead of
walking each node's previous siblings. Element ordinals ignore inter-element
whitespace and remain stable across reopening the source. COM identities and
their references live only inside the current document pass. Documents without
selected notes take the fast path without building this index. The log's
`Note structure index: elements=... lookups=...` counters expose the actual
index visits and lookups without changing the plug-in ABI.

Image selection follows XHTML-relative paths, including parent segments,
UTF-8 URL escapes and Cyrillic names. `img`, `srcset`, `picture` sources,
`figure`, SVG `image` references and image `object data` are supported. A
missing candidate can fall back to an available supported candidate. Only
referenced resources and the selected cover are embedded; a referenced local
image omitted from the manifest can also be recovered through the same guarded
path resolver. The importer does not scan and embed an entire Images folder.
Media queries, responsive layout and browser viewport selection are not
reproduced: the first available supported candidate is selected.

The **Section nesting** setting offers three modes:

- **Automatic** (default) uses heading levels, explicit section containers and
  reliable navigation boundaries. Ambiguous regions use a flat structure.
- **Flat** puts all main-body sections on one level, preserving reading order.
- **EPUB table of contents** uses the mapped NAV/NCX hierarchy wherever it fits
  reading order.

The import dialog remembers the confirmed choice. The equivalent batch switch
is `--section-mode auto|flat|toc`. The legacy `--split-sections` and
`--no-split-sections` switches select automatic and flat mode, respectively.

Visible headings can be refined by nearby NAV/NCX entries and labels such as
`title` and `aria-label`. When a heading consists of an image, the importer
keeps the image and uses a reliable textual label when available. It can join a
chapter number and name in one title and promote a genuine book title to the
main body. Poem markup and relevant CSS preserve stanzas and verse lines.
Parents containing only child sections have no filler paragraph.
The EPUB 3 `toc` navigation tree (or EPUB 2 NCX `navMap`) can also join parts
and chapters stored in different XHTML files. Fragment targets are mapped to
existing sections; repeated TOC links do not duplicate source content.
`page-list` and other navigation lists do not define chapter nesting. Spine
order takes precedence: a TOC relationship is applied only at a contiguous
reading-order boundary; conflicts produce a warning, rather than moving text.
Absent or incomplete TOC data does not invent parent relationships. Disabling
navigation titles also disables TOC-based nesting.
When FB2 requires choosing between child sections and paragraph content, real
text runs are wrapped in anonymous child sections in their original order.
After nesting, an independent section containing only its source title is
preserved once as emphasized paragraph text, with a structure-conversion
warning. A title-only parent with children retains its actual title. Neither
case needs filler text, blank paragraphs or disabled schema validation.
Extraction failures are diagnostics, never a "chapter text was not extracted"
sentence inserted into the book.

Each EPUB import generates a new UUID for `document-info/id`. An ISBN goes in
`publish-info/isbn`. Binary records follow the cover, then first use in the main
body and additional bodies. Image-only paragraphs can become block images with
schema-compatible spacing. The importer keeps referenced IDs and removes
unused technical anchors. A superscript wrapper around a confirmed note marker
can be removed without changing ordinary superscripts. EPUB backlinks follow
the backlink removal option.

XML syntax, unique IDs, image binaries and internal FB2 targets are always
checked. The validation option additionally checks the shipped FB2 XSD through
MSXML 6. `FictionBook.xsd` and its included schemas must be present in the
runtime root, one directory above `Plugins/ImportEPUB.dll`; missing schemas and
invalid output cause conversion failure. `--no-validate` disables only XSD
validation, not basic XML/reference integrity checks.

The import log records found/imported/lost note references and image
references/used/imported/skipped resources. A successful partial import returns
warnings through the existing BSTR diagnostic output of the C ABI, the COM v2
host's `import-warning` message, and the legacy dialog. The batch tool includes
these diagnostics in `OK_WITH_WARNINGS` reports. Consumers of the C ABI must
release both returned BSTRs even on success. No interfaces, method signatures,
GUIDs or structure layouts have changed.

### Short content regression

After building Release Win32 `ImportEPUB` and `ImportEPUBBatch` with strict
first-party warnings, run:

```powershell
./tools/tests/test-import-epub-fidelity.ps1
./tools/tests/test-import-epub-v2-runtime.ps1
./tools/tests/test-import-epub-batch-dll-abi.ps1 -DllPath out/Release/Plugins/ImportEPUB.dll
```

The Python test creates small synthetic EPUB 2/3 archives and invokes the real
batch/DLL converter. Assertions cover actual text, note targets, hierarchy,
binary bytes, warning diagnostics, options and all SVG modes. A separate .NET
XML reader validates every successful result against the repository's FB2 XSD.
The test requires Windows, Python 3 and Windows PowerShell; it does not require
third-party Python packages and does not run a book corpus.
Additional cases cover anchors inside multi-paragraph list/semantic notes,
neighboring notes, note images, embedded notes and backlink options; NCX/nav
cross-file and three-level hierarchy, mixed parent text, title-only leaves,
absent/incomplete/conflicting navigation, repeated fragment targets and
excluded page lists; symbolic/letter markers, ordinary lookalike links,
ambiguous note boundaries and disabled import options. Existing image, SVG,
encoding, traversal and ID regressions remain in the same short test contour.
Residual cases check non-spine continuations, multiple notes with ambiguous
text, formatted/link/image fragments, unchanged spine behavior, note/backlink
options, nested containers, duplicate IDs and whitespace-stable reparsing.
Two small 1000/3000-paragraph samples, with and without notes, check index visit
and lookup counts as well as reporting elapsed batch/DLL conversion time.
These are bounded scaling checks, not a stress or book-corpus run.

Synthetic results do not establish that particular e-paper source books are
fixed. Those books and Windows 7 SP1 require direct verification in the
corresponding environment.

The dialog has five native tabs: content, images, links and notes, cleanup,
and diagnostics. Defaults, Import and Cancel remain accessible below the pages.
Defaults affect every tab; switching tabs preserves edits. Import confirms and
saves the parameters; Cancel restores the original parameters. The same rules
apply when opening settings from the file picker. A save error keeps the dialog
and its edited values open. Ctrl+Tab and Ctrl+Shift+Tab switch pages; Tab and
Shift+Tab move focus among visible controls. The window position and size are
remembered independently of confirmation; see [settings storage](README.md#где-сохраняются-настройки-dll).

## SVG

`ImportEPUBLunaSVG.dll` is an optional helper dynamically loaded from the plug-in directory or beside the batch utility. Its pinned LunaSVG/PlutoVG source is in `third_party/lunasvg`; build products go to `build/lib/lunasvg`. SVG can be kept, rasterized to PNG/JPEG, or skipped. If the helper is unavailable or rendering fails, the importer retains its visible fallback behavior.

## Batch utility

Run `ImportEPUBBatch.exe --help` for the exact interface. It supports one EPUB or `--batch` directories, recursive and tree-preserving output, overwrite or resume behavior, CSV/HTML reports, profiles (`full`, `text`, `minimal`), and individual switches for covers, images, notes, tables, lists, links, semantic CSS, service pages and validation. `--svg keep|png|jpg|skip` selects SVG mode.

Manual corpus helpers live in `tools/tests/manual/import-epub`. They accept explicit input paths and write default results below `out/manual/import-epub`. The regression checker verifies failed rows, binary images, SVG conversion, note links, tables and duplicate IDs from a batch CSV report.

## Limits and diagnostics

DRM, fixed-layout EPUB, JavaScript, MathML, audio and video are not imported. Visual CSS is not reproduced wholesale; semantic classes and `epub:type` are used where applicable. CSS `@page` controls page layout, which FB2 cannot represent; it is not applied and is reported once per import. Other unsupported at-rule types are also reported once per type, without treating their conditional contents as unconditional styles. ZIP extraction uses the Windows ZIP provider and guards against traversal and reparse-point escapes. MSXML is consumed through the SDK header, so static analysis does not need pre-generated type-library files.
