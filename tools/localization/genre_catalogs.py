"""Validate the shared genre taxonomy and render the editor's UTF-8 menu tables."""
from collections import Counter, defaultdict
import re
import unicodedata
import xml.etree.ElementTree as ET


LAYOUT = 'localization/genres/catalog-layout.json'
SCHEMA = 'runtime/FictionBookGenres.xsd'
FILES = {'standard': 'genres.standard.txt', 'librusec': 'genres.librusec.txt'}
MAX_LINE_BYTES = 1023  # fgets(buffer, 1024, ...) reserves one byte for NUL.


def name_key(genre):
    return f'genre.name.{genre}'


def group_key(group):
    return f'genre.group.{group}.name'


def label_error(value, genre_id=None):
    if not value or value != value.strip():
        return 'пустая подпись жанра или пробелы по краям'
    if any(unicodedata.category(char) in {'Cc', 'Cs', 'Zl', 'Zp'} or char in '\ufeff\ufffd' for char in value):
        return 'недопустимый символ в подписи жанра'
    prefix_bytes = len(genre_id) + 2 if genre_id else 0
    if prefix_bytes + len(value.encode('utf-8')) + 1 > MAX_LINE_BYTES:
        return f'строка каталога жанров превышает {MAX_LINE_BYTES} байт с переводом строки'
    return None


def contexts(layout, schema, keys, languages):
    known = {element.attrib['value'] for element in ET.fromstring(schema).findall('.//{*}enumeration')}
    legacy = layout.get('legacyIds', {})
    if (layout.get('formatVersion') != 1 or layout['catalogs'].keys() != FILES.keys()
            or set(legacy) != {'economics_ref'} or not legacy['economics_ref']):
        raise ValueError(f'{LAYOUT}: неподдерживаемая структура каталогов или список исторических ID')
    references = defaultdict(list)
    genre_id_by_key = {}
    for catalog, groups in layout['catalogs'].items():
        if not groups:
            raise ValueError(f'{catalog}: пустой каталог жанров')
        seen = set()
        for entry in groups:
            group, genres = entry['group'], entry['genres']
            if (not re.fullmatch(r'[a-z][a-z-]*', group) or group in seen
                    or not genres or set(entry) - {'group', 'genres', 'alternateOrder'}):
                raise ValueError(f'{catalog}/{group}: некорректная или повторная группа жанров')
            seen.add(group)
            references[group_key(group)].append(catalog)
            alternate = entry.get('alternateOrder')
            if alternate is not None:
                if (set(alternate) != {'locales', 'genres'} or not alternate['locales']
                        or len(alternate['locales']) != len(set(alternate['locales']))
                        or set(alternate['locales']) - languages.keys()
                        or Counter(alternate['genres']) != Counter(genres)):
                    raise ValueError(f'{catalog}/{group}: альтернативный порядок меняет состав группы')
            for genre in genres:
                if not re.fullmatch(r'[a-z][a-z0-9_]*', genre) or (
                        genre not in known and (catalog != 'standard' or genre not in legacy)):
                    raise ValueError(f'{catalog}/{group}: неизвестный ID жанра {genre!r}')
                key = name_key(genre)
                genre_id_by_key[key] = genre
                location = f'{catalog}/{group}'
                if location not in references[key]:
                    references[key].append(location)
    if references.keys() != set(keys):
        missing = sorted(references.keys() - set(keys))
        orphaned = sorted(set(keys) - references.keys())
        raise ValueError(f'{LAYOUT}: отсутствуют ключи {missing}, лишние ключи {orphaned}')
    return references, genre_id_by_key


def render(layout, entries, locales, source):
    for locale in sorted(locales):
        def label(key):
            row = entries[key]
            return row.get(locale, row[source])

        for catalog, filename in FILES.items():
            lines = []
            for entry in layout['catalogs'][catalog]:
                lines.append(label(group_key(entry['group'])))
                alternate = entry.get('alternateOrder')
                genres = alternate['genres'] if alternate and locale in alternate['locales'] else entry['genres']
                lines.extend(f' {genre} {label(name_key(genre))}' for genre in genres)
            yield f'{locale}/{filename}', ('\n'.join(lines) + '\n').encode('utf-8')
