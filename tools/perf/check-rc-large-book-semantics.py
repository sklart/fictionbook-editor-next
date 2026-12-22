from __future__ import annotations

import argparse
import base64
from collections import Counter
import hashlib
import json
from pathlib import Path
import sys

from lxml import etree

ROOT = Path(__file__).resolve().parents[2]
FB = 'http://www.gribuser.ru/xml/fictionbook/2.0'
XLINK = '{http://www.w3.org/1999/xlink}href'
NS = {'fb': FB}
# Only element-only FB2 containers: whitespace in every mixed-content node
# (especially paragraphs, table cells and inline markup) must remain exact.
ELEMENT_ONLY = {f'{{{FB}}}{name}' for name in (
    'FictionBook', 'description', 'title-info', 'src-title-info', 'document-info', 'publish-info',
    'author', 'translator', 'coverpage', 'annotation', 'history', 'body', 'section',
    'title', 'epigraph', 'cite', 'poem', 'stanza', 'table', 'tr',
)}
BINARY = f'{{{FB}}}binary'


def digest_file(path: Path) -> str:
    with path.open('rb') as f:
        return hashlib.file_digest(f, 'sha256').hexdigest()


def fingerprint(path: Path, schema: etree.XMLSchema, expected_anchor: str | None = None):
    parser = etree.XMLParser(resolve_entities=False, no_network=True, remove_blank_text=False)
    doc = etree.parse(str(path), parser)
    if doc.docinfo.doctype:
        raise ValueError(f'{path}: DTD forbidden')
    schema.assertValid(doc)
    root = doc.getroot()
    anchors = root.xpath('.//fb:p[@id="perf-last"]', namespaces=NS)
    if len(anchors) != 1 or len(anchors[0]):
        raise ValueError(f'{path}: exact plain perf-last anchor required')
    actual_anchor = anchors[0].text
    if expected_anchor is not None:
        anchors[0].text = expected_anchor
    counts = Counter()
    ids = set()
    links = Counter()
    binaries = {}
    semantic = hashlib.sha256()
    def feed(*fields):
        # JSON array framing disambiguates arbitrary Unicode strings.
        semantic.update(json.dumps(fields, ensure_ascii=False, separators=(',', ':')).encode('utf-8'))
        semantic.update(b'\n')
    def text(value, parent_tag):
        if value is not None and not (parent_tag in ELEMENT_ONLY and value.strip() == ''):
            feed('text', value)
    def visit(node):
        if isinstance(node, etree._Comment):
            counts['comments'] += 1
            feed('comment', node.text)
            return
        if isinstance(node, etree._ProcessingInstruction):
            counts['processing-instructions'] += 1
            feed('pi', node.target, node.text)
            return
        if not isinstance(node.tag, str):
            raise ValueError('Unsupported XML node')
        counts[node.tag] += 1
        attributes = sorted(node.attrib.items())
        feed('start', node.tag, attributes)
        identity = node.get('id')
        if identity:
            if identity in ids:
                raise ValueError(f'Duplicate ID {identity}')
            ids.add(identity)
        href = node.get(XLINK)
        if href is not None:
            links[href] += 1
        if node.tag == BINARY:
            if len(node):
                raise ValueError('Unexpected child elements in binary content')
            raw = base64.b64decode(''.join((node.text or '').split()), validate=True)
            if not identity:
                raise ValueError('Missing binary ID')
            binary = {'mime': node.get('content-type'), 'bytes': len(raw), 'sha256': hashlib.sha256(raw).hexdigest()}
            binaries[identity] = binary
            feed('decoded-binary', binary)
        else:
            text(node.text, node.tag)
            for child in node:
                visit(child)
                text(child.tail, node.tag)
        feed('end', node.tag)
    # Top-level comments/PIs are part of the XML document, too.
    siblings_before = []
    before = root.getprevious()
    while before is not None:
        siblings_before.append(before)
        before = before.getprevious()
    for node in reversed(siblings_before):
        visit(node)
    visit(root)
    after = root.getnext()
    while after is not None:
        visit(after)
        after = after.getnext()
    missing = sorted(ref for ref in links if ref.startswith('#') and ref[1:] not in ids)
    if missing:
        raise ValueError(f'{path}: unresolved internal links {missing[:20]}')
    return {
        'path': str(path), 'bytes': path.stat().st_size, 'raw_sha256': digest_file(path),
        'encoding': doc.docinfo.encoding.upper(), 'xsd': 'PASS', 'anchor_on_disk': actual_anchor,
        'anchor_for_oracle': anchors[0].text, 'semantic_sha256': semantic.hexdigest(),
        'element_counts': dict(sorted(counts.items())), 'links': dict(sorted(links.items())),
        'id_count': len(ids), 'binaries': bins_sorted(binaries),
    }


def bins_sorted(value):
    return dict(sorted(value.items()))


def compare(expected, actual):
    keys = ('encoding', 'anchor_for_oracle', 'semantic_sha256', 'element_counts', 'links', 'id_count', 'binaries')
    return [key for key in keys if expected[key] != actual[key]]


def main():
    parser = argparse.ArgumentParser(description='Validate full FB2 content, binary bytes, links, encoding, and an exact intended edit.')
    parser.add_argument('--source', required=True, type=Path)
    parser.add_argument('--saved', required=True, type=Path)
    parser.add_argument('--reopened', type=Path)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument('--acceptance-roundtrip', action='store_true')
    mode.add_argument('--unchanged', action='store_true')
    mode.add_argument('--expect-anchor')
    parser.add_argument('--report', required=True, type=Path)
    args = parser.parse_args()
    result = {'status': 'FAIL'}
    try:
        schema = etree.XMLSchema(etree.parse(str(ROOT/'runtime/FictionBook.xsd')))
        source = fingerprint(args.source, schema)
        desired = source['anchor_on_disk']
        if args.acceptance_roundtrip:
            desired = 'Source edit ' + desired
            desired = desired[:5] + 'Z' + desired[5:]
        elif args.expect_anchor is not None:
            desired = args.expect_anchor
        expected = source if desired == source['anchor_on_disk'] else fingerprint(args.source, schema, desired)
        actual = fingerprint(args.saved, schema)
        result.update(source=source, expected=expected, saved=actual)
        mismatches = compare(expected, actual)
        if args.reopened:
            reopened = fingerprint(args.reopened, schema)
            result['reopened'] = reopened
            mismatches += ['reopened.' + field for field in compare(actual, reopened)]
        result['mismatches'] = mismatches
        result['status'] = 'PASS' if not mismatches else 'FAIL'
    except (ValueError, etree.LxmlError, OSError) as exc:
        result['error'] = str(exc)
    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(json.dumps(result, ensure_ascii=False, indent=2)+'\n', encoding='utf-8')
    print(f"FB2 semantic oracle {result['status']}: {args.report}")
    return 0 if result['status'] == 'PASS' else 1


if __name__ == '__main__':
    sys.exit(main())
