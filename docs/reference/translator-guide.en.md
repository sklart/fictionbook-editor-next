# Translating FictionBook Editor Next

Choose Editor, Plugins, or Installer and select your language. English is the source language. A translation key identifies a string in the application. Keep the key and translate its value. Leave resource IDs, file paths, language codes, and the repository's translation map to maintainers.

If a string is missing in your language, the program may display its English fallback. This fallback does not count as a translation. The Installer has an explicit per-language English fallback for untranslated strings.

## Text and terminology

- Use the glossary for product names and technical terms. Keep FictionBook Editor Next, FictionBook Validator, FBE Next, FB2, FB3, EPUB, DOCX, HTML, XML, XSD, and XPath intact. Use surrounding words or punctuation to fit the sentence.
- Keep placeholders such as %s, %d, %Iu, %llu, %1, and %%. Retain the type and order of unnumbered arguments. A numbered argument may move with its own number. Keep literal percent signs and changes in punctuation separate from placeholders.
- In Installer strings, preserve NSIS variables and escapes such as $\r$\n. Use the existing convention for quotes and line breaks. Ask for clarification if a sequence is unfamiliar.
- A single ampersand in a menu label assigns the following letter or digit as the access key. Use two ampersands to show a literal ampersand. Keep the required number of access keys and choose a different letter from neighboring items in the same menu. Keep the keyboard shortcut after a tab unchanged.
- Preserve plain ampersands. Win32 mnemonic examples are `&File` and `F&ile`, and `A && B` displays a literal ampersand in a menu. Forms such as `&amp;`, `&#38;`, and `&#x26;` corrupt access keys. Keep `&nbsp;` and other XML entities when the source explicitly uses them as technical literals.
- Give built-in search presets concise action names without a “Search template” prefix. Describe the search or replacement in the description field. Consult the preset's editor mode, category and `PRESET` definition in the Weblate Explanation field. The preset IDs, expressions and replacement patterns are managed in source code.
- The maintainer publishes context generated from `key-map.json` in the source string's Explanation field. Use regular Weblate comments for questions and reviewer notes. Updates preserve those notes and the surrounding human-written explanation.
- Preserve technical tags, quotation marks, and significant whitespace. Suggest separate changes to a glossary term if a translation would affect several strings.

If the purpose of a string is unclear, give its key, language, and the screen or action where you found it. Describe the ambiguity and attach a screenshot when useful. Remove personal data before attaching a screenshot. Use the comment or context field in Weblate. You can also send the same information with a GitHub proposal.

## Review and release

A reviewer checks meaning, placeholders, and consistency with the interface. Check a test build with the target language at your usual display scale. Look for clipped text, unsuitable wrapping, and conflicting access keys. Installer translations should be checked on the appropriate page in an isolated test installation.

The first GitHub PR contains proposed translations. A maintainer checks the proposal and imports approved translations into the production catalogs. If English or the current translation has changed, the reviewer compares both versions and confirms the wording. The project's Localization checks verify that the final files agree. The owner accepts the synchronized changes through the normal release process.

Existing translations may still need review. Please use the project's proposed workflow and the [Russian guide and glossary](translator-guide.md) for additional terminology. [Maintainer guide](weblate-integration.md).
