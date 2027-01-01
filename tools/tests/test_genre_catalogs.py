"""Focused contracts for genre structure, translation and deployed text tables."""
from copy import deepcopy
import json
from pathlib import Path
import sys
import unittest
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools' / 'localization'))
import genre_catalogs as genres
from weblate_bridge import Catalogs, parse
from weblate_quality import validate_translation


def read(name):
    return (ROOT / name).read_bytes()


def items(content):
    groups = []
    for line in content.splitlines():
        if line.startswith(b' '):
            id_bytes, label = line[1:].split(b' ', 1)
            groups[-1][1].append((id_bytes.decode('ascii'), label.decode('utf-8')))
        else:
            groups.append((line.decode('utf-8'), []))
    return groups


class GenreCatalogTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.model = Catalogs(read)
        cls.layout = cls.model.genre_layout
        cls.keys = {key for key, detail in cls.model.origins.items() if detail['weblateComponent'] == 'genres'}

    def render(self, entries=None):
        return dict(genres.render(self.layout, entries or self.model.entries, self.model.languages, self.model.source))

    def test_complete_reproducible_tables_with_exact_ids_and_orders(self):
        tables = self.render()
        self.assertEqual(tables, self.render())
        self.assertEqual(len(tables), 24)
        manifest = parse(read('packaging/package-manifest.json'), 'package manifest')
        self.assertEqual(set(manifest['core']['genreLocaleFiles']), set(genres.FILES.values()))
        self.assertEqual(len(self.keys), 272)
        schema = {e.attrib['value'] for e in ET.fromstring(read(genres.SCHEMA)).findall('.//{*}enumeration')}
        for locale in self.model.languages:
            for catalog, group_rows in self.layout['catalogs'].items():
                content = tables[f'{locale}/{genres.FILES[catalog]}']
                self.assertTrue(content.endswith(b'\n'))
                self.assertFalse(content.startswith(b'\xef\xbb\xbf'))
                self.assertLessEqual(max(map(len, content.splitlines(keepends=True))), genres.MAX_LINE_BYTES)
                parsed = items(content)
                self.assertEqual(len(parsed), 16 if catalog == 'standard' else 21)
                self.assertEqual(sum(len(rows) for _, rows in parsed), 140 if catalog == 'standard' else 268)
                for (_, rows), layout_group in zip(parsed, group_rows, strict=True):
                    override = layout_group.get('alternateOrder')
                    expected = override['genres'] if override and locale in override['locales'] else layout_group['genres']
                    self.assertEqual([genre for genre, _ in rows], expected)
                ids = {genre for _, rows in parsed for genre, _ in rows}
                if catalog == 'librusec':
                    self.assertEqual(ids, schema)
                else:
                    self.assertEqual(ids - schema, {'economics_ref'})

    def test_shared_id_labels_and_per_entry_fallback(self):
        inputs = dict(self.model.entries)
        key = 'genre.name.sf_fantasy'
        localized = inputs[key]['es-ES'].encode('utf-8')
        fallback = inputs[key][self.model.source].encode('utf-8')
        self.assertNotEqual(localized, fallback)
        inputs[key] = {locale: label for locale, label in inputs[key].items() if locale != 'es-ES'}
        without_translation = self.render(inputs)
        original = self.render()
        targets = {f'es-ES/{name}' for name in genres.FILES.values()}
        self.assertEqual({name for name in without_translation if without_translation[name] != original[name]}, targets)
        for name in targets:
            expected = original[name].replace(b' sf_fantasy ' + localized + b'\n', b' sf_fantasy ' + fallback + b'\n')
            self.assertEqual(without_translation[name], expected)
        self.assertIn(' sf_space_opera Космічна опера\n'.encode(), original['uk-UA/genres.librusec.txt'])
        self.assertNotIn(b' sf_space_opera ', original['uk-UA/genres.standard.txt'])

    def test_malformed_labels_and_ids_are_rejected(self):
        detail = self.model.origins['genre.name.sf_fantasy']
        for value in ('', ' leading space', 'tab\tinside', 'two\nlines', '\ufeffBOM', '\ufffd', 'Ж' * 520, 'A &amp; B'):
            with self.subTest(value=value[:32]):
                errors, _ = validate_translation(detail, 'Fantasy', value)
                self.assertTrue(errors)
        long_label = 'Ж' * 503
        self.assertIsNone(genres.label_error(long_label, 'sf_fantasy'))
        self.assertEqual(validate_translation(detail, 'Fantasy', 'Українське фентезі & міфи'), ([], []))
        with self.assertRaisesRegex(ValueError, 'Дублирующийся JSON-ключ'):
            parse(b'{"genre.name.sf_fantasy": "First", "genre.name.sf_fantasy": "Second"}', 'proposal')
        layout = deepcopy(self.layout)
        layout['catalogs']['librusec'][0]['genres'][0] = 'unknown_genre'
        with self.assertRaisesRegex(ValueError, 'неизвестный ID'):
            genres.contexts(layout, read(genres.SCHEMA), self.keys, self.model.languages)
        layout = deepcopy(self.layout)
        layout['catalogs']['standard'][2]['alternateOrder']['genres'].pop()
        with self.assertRaisesRegex(ValueError, 'меняет состав'):
            genres.contexts(layout, read(genres.SCHEMA), self.keys, self.model.languages)


if __name__ == '__main__':
    unittest.main()
