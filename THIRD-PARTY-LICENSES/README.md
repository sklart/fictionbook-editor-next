# Third-party license files in release packages

`tools/build/stage-core.ps1` creates the complete license layout in Core;
Portable and Installer consume that Core unchanged. The files are:

| File | Source in this repository |
| --- | --- |
| `Scintilla-Lexilla.txt` | `third_party/scintilla/License.txt` |
| `PCRE2.txt` | `third_party/pcre2/LICENCE.md` |
| `Hunspell.txt` | `third_party/hunspell/license.hunspell` |
| `Hunspell-MySpell.txt` | `third_party/hunspell/license.myspell` |
| `libwebp.txt` | `third_party/libwebp/COPYING` |
| `OpenJPEG.txt` | `third_party/openjpeg/LICENSE` |
| `libheif.txt` | `third_party/libheif/COPYING` |
| `libde265.txt` | `third_party/libde265/COPYING` |
| `libaom.txt` | `third_party/aom/LICENSE` |
| `libaom-PATENTS.txt` | `third_party/aom/PATENTS` |
| `libarchive.txt` | `third_party/libarchive/COPYING` |
| `LunaSVG.txt` | `third_party/lunasvg/LICENSE` |
| `PlutoVG.txt` | `third_party/lunasvg/plutovg/LICENSE` |
| `Theme-palettes-MIT.txt` | adapted interface and XML palette attribution and MIT text |
| `Bootstrap-Icons-MIT.txt` | `twbs/icons` v1.13.1 MIT license for the Gear fill and Terminal fill icons |
| `FrostFern-MIT.txt` | FrostFern procedural ice geometry and optical-density algorithm, MIT permission text |
| `UAC.txt` | `third_party/uac/License.txt` |
| `WTL-MS-PL.txt` | license identifier and canonical source for WTL |
| `Dictionary-en_US.txt` | English Speller Database / SCOWL 2026.02.25 release notice and license |
| `Dictionary-de_DE.txt` | igerman98 / frami German Hunspell Dictionary 20161207+frami20170109 GPL-2.0 OR GPL-3.0 license |
| `Dictionary-ru_RU.txt` | Goudron Russian Hunspell Dictionary 1.0.9 MPL-2.0 license |
| `Dictionary-uk_UA.txt` | VESUM / dict_uk 6.8.6 Hunspell-distribution MPL-1.1 notice |

PCRE2's `deps/sljit/LICENSE` must additionally be included when the PCRE2 JIT
is enabled in a release build. The current FBE build enables JIT and includes
`PCRE2-SLJIT.txt` from that upstream path.

Development diagnostics acquire separate upstream assets. Their exact versions,
sources and SHA-256 digests are recorded in [the tool lock](../tools/quality/toolchain.json)
and, for the matching i386 profile runtime, in
[the LLVM preparation script](../tools/build/prepare-ubsan-llvm.ps1).

| Development component | License and source |
| --- | --- |
| LLVM, Clang and compiler-rt | [Apache-2.0 with LLVM exceptions](https://github.com/llvm/llvm-project/blob/llvmorg-23.1.7/LICENSE.TXT) |
| Cppcheck | [GNU GPL v3](https://github.com/cppcheck-opensource/cppcheck/blob/2.23.0/COPYING) |
| OSV-Scanner | [Apache-2.0](https://github.com/google/osv-scanner/blob/v2.8.0/LICENSE) |
| Tracy | [BSD-3-Clause](https://github.com/wolfpld/tracy/blob/v0.15.1/LICENSE) |
