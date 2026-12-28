# Third-party notices

This register is generated from the source trees and build inputs currently
used by FictionBook Editor Next.  “Bundled” means that the component's code or
binary is included in a normal application release; “build-time” means that it
is needed to build the project but is not shipped as a separate component.

| Component | Version in this tree | License | Use | Upstream |
| --- | --- | --- | --- | --- |
| Scintilla | 5.7.0 | Scintilla License (permissive) | XML source editor; `Scintilla.dll` is bundled | <https://www.scintilla.org/> |
| Lexilla | 5.6.0 | Scintilla License (permissive) | Lexers for Scintilla; `Lexilla.dll` is bundled | <https://www.scintilla.org/Lexilla.html> |
| PCRE2 | 10.50 | BSD-3-Clause with PCRE2 exception | Regular-expression backend, statically linked into FBE with SLJIT (BSD-2-Clause) | <https://github.com/PCRE2Project/pcre2> |
| Hunspell | 1.7.6 | MPL-1.1 OR GPL-2.0-or-later OR LGPL-2.1-or-later | Spell checking, statically linked into FBE | <https://github.com/hunspell/hunspell> |
| English Speller Database / SCOWL | 2026.02.25 | SCOWL permissive license; BSD license for the affix file | Bundled English (`en_US`) spell-check dictionary | <https://github.com/en-wl/wordlist> |
| igerman98 / frami German Hunspell Dictionary | 20161207+frami20170109 | GPL-2.0 OR GPL-3.0 | Bundled German (`de_DE`) spell-check dictionary | <https://github.com/LibreOffice/dictionaries> |
| Goudron Russian Hunspell Dictionary | 1.0.9 | MPL-2.0 | Bundled Russian (`ru_RU`) spell-check dictionary | <https://github.com/Goudron/ru-spelling-dictionary> |
| VESUM / dict_uk | 6.8.6 | MPL-1.1 (Hunspell distribution) | Bundled Ukrainian (`uk_UA`) spell-check dictionary | <https://github.com/brown-uk/dict_uk> |
| libwebp | 1.6.0 | BSD-3-Clause | Static WebP decoder linked into FBE | <https://chromium.googlesource.com/webm/libwebp> |
| OpenJPEG | 2.5.4 + `d33cbecc148d3affcdf403211fddc2cc5d442379` | BSD-2-Clause | JPEG 2000 decoder build input for FBE | <https://github.com/uclouvain/openjpeg> |
| libheif | 1.23.7 | LGPL-2.1-or-later | Static ISO-BMFF/HEIF container reader in FBE; AVIF/HEIC/HEIF decoding only | <https://github.com/strukturag/libheif> |
| libde265 | 1.1.3 | LGPL-2.1-or-later | Static HEVC decoder used by bundled libheif | <https://github.com/strukturag/libde265> |
| libaom | 3.15.3 | BSD-2-Clause and Alliance for Open Media Patent License 1.0 | Static AV1 decoder used by bundled libheif | <https://aomedia.googlesource.com/aom> |
| zlib | 1.4 | zlib License | Static DEFLATE backend used by libarchive, Mobipocket import, and Cairo | <https://github.com/madler/zlib> |
| libmobi | 0.12 | LGPL-3.0-or-later | Mobipocket parser bundled as replaceable `Plugins/mobi.dll` | <https://github.com/bfabiszewski/libmobi/releases/tag/v0.12> |
| Cairo | 1.18.6 | LGPL-2.1 or MPL-1.1 | PDF backend bundled as `Plugins/cairo-2.dll` | <https://www.cairographics.org/releases/cairo-1.18.6.tar.xz> |
| Pixman | 0.46.4 | Permissive notices in upstream COPYING | Raster operations linked into Cairo | <https://www.cairographics.org/releases/pixman-0.46.4.tar.gz> |
| Meson | 1.10.0 | Apache-2.0 | Build-time tool for Cairo and Pixman | <https://github.com/mesonbuild/meson> |
| libarchive | 3.8.12 | BSD-2-Clause | Static ZIP/RAR/RAR5 reader and ZIP writer linked into FBE | <https://github.com/libarchive/libarchive> |
| FictionBook 3 normative schemas | `92bdc0d1fe89d9ac122ad342fd3c4cdc81a11c24` | Litres unmodified redistribution terms | Original schema files and copyright notice in `runtime/FB3Schemas` | <https://github.com/gribuser/FB3/tree/92bdc0d1fe89d9ac122ad342fd3c4cdc81a11c24> |
| Windows Template Library (WTL) | 10.01 | MS-PL | UI and Windows shell components, compiled into FBE, FBV, and FBShell | <https://sourceforge.net/projects/wtl/> |
| LunaSVG | 3.5.0 | MIT | SVG renderer linked into `ImportEPUBLunaSVG.dll` and `ImportFB3.dll` | <https://github.com/sammycage/lunasvg> |
| PlutoVG | 1.3.3 | MIT | LunaSVG raster backend linked into `ImportEPUBLunaSVG.dll` and `ImportFB3.dll` | <https://github.com/sammycage/plutovg> |
| Microsoft Fluent UI System Icons — Pin | a347af95478f989038cccbf085978865264c048a | MIT | Regular/Filled Pin SVGs rasterized into FBE at build time | <https://github.com/microsoft/fluentui-system-icons> |
| Bootstrap Icons - Gear fill and Terminal fill | 1.13.1 | MIT | Batch settings glyph and Windows resource icon for FBEConvertCLI | <https://github.com/twbs/icons/tree/v1.13.1> |
| UPX | 5.3.1 | GPL-2.0-or-later with UPX exception | Optional build-time executable packer; disabled for standard builds | <https://github.com/upx/upx> |
| UAC plugin helper | 0.2.4c (source snapshot; manual review) | zlib/libpng license | Build-time UAC support for the NSIS installer | <https://nsis.sourceforge.io/UAC_plug-in> |

## FrostFern procedural winter glass

FrostFern contributors (Copyright (c) 2026) supplied the MIT-licensed
FrostFern demonstration. FBE adapts its procedural feather generator,
optical-density accumulation, and per-pixel growth/thaw functions in
`src/fbe/AboutFrost.h`. The complete permission notice is shipped with
`THIRD-PARTY-LICENSES/FrostFern-MIT.txt`.

## Bundled 3D assets

The bundled 3D assets by Tevy (`tevy.dev`) are adapted from v1 models and
distributed under CC0 1.0. The source models and license text are recorded in
`src/fbe/res/about-winter/source/`. [Tree](https://tevy.dev/models/christmas-tree) · [Snowman](https://tevy.dev/models/snowman) · [Sack](https://tevy.dev/models/sack-of-presents) · [Book](https://tevy.dev/models/open-book) · [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/)

| Source GLB | SHA-256 | Adaptations |
| --- | --- | --- |
| `christmas-tree.glb` | `6fc2c6f190dbf0e89d54435c6be4d6fd454f7b0f52b290a4b90f52f948f6254e` | Removed the stand and selected ornaments. Adjusted foliage and lamp colors and lamp size. |
| `christmas-tree-lod1.glb` | `80971e8ecbb3cfba1671c2995b256c67a59c6ab5e3c3ba4857f6242eb6b75232` | Applied the same changes to the lower-detail mesh. |
| `snowman.glb` | `f0b5d9e7df87bc135d416e5b8854e7cbb06bf50da27bf2d1ca7475509789c606` | Adjusted the pose and separated the moving parts. |
| `sack-of-presents.glb` | `f6fda9e7dad348722c77812809b81cbbb17cddd7818c4f6997683e50f4c43cc0` | Converted the mesh and textures to the application resource format. |
| `open-book.glb` | `aaefe16d32181dc970cd451e6ee0a6ad729c159f1e1a852e3f65907d5b67c32e` | Converted the mesh and textures to the application resource format. |

### Ded Moroz character

“Дед мороз” by `osipova.roel` is licensed under Creative Commons Attribution
4.0 International. [Original model](https://sketchfab.com/3d-models/75bf0cce053f4ae8837afebc4ecdbf0d) · [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)

Supplied `Ded_Moroz.glb` SHA-256:
`b2618af5cdff66ef8f9b574af6150801f6dcdebd91a303caaa210b5486e7c91a`.
The supplied model has revised geometry, textures and materials. The editor
adapts the materials and texture for its renderer and places the body, sack
and staff in the scene.

## Bundled XML source-editor palettes

The 21 JSON palettes in `runtime/Themes` adapt the names and base colours of
the following upstream projects to FBE Next's own 23 logical XML-editor roles;
they are not copies of the upstream extensions' source code.  The palette
metadata and its adapted colour values are distributed under MIT terms.  The
complete text is shipped as `THIRD-PARTY-LICENSES/Theme-palettes-MIT.txt`.

| Upstream | Revision used for attribution | Bundled palettes |
| --- | --- | --- |
| Microsoft VS Code (<https://github.com/microsoft/vscode>) | main | Dark+, Light Modern, Quiet Light |
| Solarized (<https://github.com/altercation/solarized>) | master | Solarized Light, Solarized Dark |
| Gruvbox (<https://github.com/morhetz/gruvbox>) | master | Gruvbox Light Medium, Gruvbox Dark Medium |
| Everforest (<https://github.com/sainnhe/everforest>) | master | Everforest Light Medium, Everforest Dark Medium |
| Flexoki (<https://github.com/kepano/flexoki>) | main | Flexoki Light, Flexoki Dark |
| Dracula Theme (<https://github.com/dracula/dracula-theme>) | master | Dracula |
| Nord (<https://github.com/nordtheme/nord>) | develop | Nord |
| Catppuccin for VS Code (<https://github.com/catppuccin/vscode>) | main | Catppuccin Latte, Catppuccin Mocha |
| Tokyo Night for VS Code (<https://github.com/enkia/tokyo-night-vscode-theme>) | master | Tokyo Night Storm |
| Ayu for VS Code (<https://github.com/ayu-theme/ayu-vscode>) | master | Ayu Mirage |
| Rosé Pine for VS Code (<https://github.com/rose-pine/vscode>) | main | Rosé Pine Moon |
| Night Owl (<https://github.com/sdras/night-owl-vscode-theme>) | main | Night Owl |
| GitHub Theme for VS Code (<https://github.com/github/github-vscode-theme>) | main | GitHub Light Default, GitHub Dark Default |

## Bundled interface palette adaptations

The interface includes Catppuccin Latte, Frappé, Macchiato and Mocha;
Solarized Light and Dark; Everforest Light Medium and Dark Medium;
Rosé Pine Moon; Dracula; Tokyo Night and Tokyo Night Storm; and Nord. These
palettes adapt colors from MIT-licensed projects to FBE Next interface roles.
The interface and XML source-editor palettes are selected and stored
independently. Some text colors
are adjusted for contrast on FBE interface surfaces.

Sources: [Catppuccin palette](https://github.com/catppuccin/palette),
[Solarized](https://github.com/altercation/solarized),
[Everforest](https://github.com/sainnhe/everforest),
[Rosé Pine for VS Code](https://github.com/rose-pine/vscode),
[Dracula Theme](https://github.com/dracula/dracula-theme),
[Tokyo Night for VS Code](https://github.com/tokyo-night/tokyo-night-vscode-theme/tree/7c0f11eaef322f293621ca7befe462214b7ea468),
and [Nord](https://github.com/nordtheme/nord/tree/1cef71605416a222e57225b544540ce0fcec18d4).
The same sources apply to the corresponding complex theme examples in
`docs/examples/complex-themes`. Copyright notices and the MIT permission text are
in `THIRD-PARTY-LICENSES/Theme-palettes-MIT.txt`.

## License texts in source and releases

The repository preserves upstream license material alongside source trees:

- `third_party/scintilla/License.txt` and `third_party/lexilla/License.txt`;
- `third_party/pcre2/LICENCE.md` (and `third_party/pcre2/deps/sljit/LICENSE`
  for the enabled JIT support);
- `third_party/hunspell/license.hunspell` and `third_party/hunspell/license.myspell`;
- `third_party/libwebp/COPYING` and `third_party/openjpeg/LICENSE`;
- `third_party/libheif/COPYING`, `third_party/libde265/COPYING`, and
  `third_party/aom/LICENSE` plus `third_party/aom/PATENTS`;
- `third_party/zlib/LICENSE` and `third_party/libarchive/COPYING`;
- `third_party/lunasvg/LICENSE` and
  `third_party/lunasvg/plutovg/LICENSE`;
- `THIRD-PARTY-LICENSES/Fluent-UI-System-Icons-MIT.txt`;
- `third_party/uac/License.txt`.

`THIRD-PARTY-LICENSES/README.md` documents the release-package layout.  WTL
headers carry the required Microsoft Public License notice; its canonical text
is available at <https://opensource.org/license/ms-pl.html>.

The project is GPL-3.0-or-later.  This register is informational and does not
replace the license terms shipped with any component.
