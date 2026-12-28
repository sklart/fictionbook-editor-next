"""Verify ExportPDF through the normal FBEConvertCLI and plugin manifest."""

import argparse
from base64 import b64encode
from io import BytesIO
import json
from os import environ
from pathlib import Path
import shutil
import subprocess

import pikepdf
import pymupdf
from PIL import Image, ImageDraw


def verify_discretionary_hyphens(initial, output, export):
    source = output / "discretionary-hyphens.fb2"
    head = initial.split(b"<body>", 1)[0].replace(
        b"<FictionBook ", b'<FictionBook xmlns:l="http://www.w3.org/1999/xlink" ')
    url = "https://example.test/" + "abcdefghijklmnopqrstuvwxyz" * 7
    original = head + (
        '<body><section><p>prior <a l:href="https://example.test/">alpha\u00adbetagamma</a> tail</p>'
        '<p>before Alpha\u00a0Beta after</p><p>before Alpha\u2011Beta after</p>'
        f'<p>{url}</p><p>' + 'cafe\u0301' * 8 + '\U0001f600</p><p>terminal\u00ad</p></section></body></FictionBook>'
    ).encode("utf-8")
    source.write_bytes(original)
    for width, opening in ((60, ["prior", "alpha\u2010"]),
                           (72, ["prior alpha\u2010", "betagamma tail"]),
                           (148, ["prior alphabetagamma tail"])):
        target = output / f"discretionary-hyphens-{width}.pdf"
        result = export(target, "--set", "export-pdf.PagePreset=custom", "--set", f"export-pdf.PageWidthMm={width}",
                        "--set", "export-pdf.PageHeightMm=210", "--set", "export-pdf.BodyFontPt=12", source=source)
        if result.returncode:
            raise RuntimeError((result.stdout + result.stderr).decode("utf-8", errors="replace"))
        with pikepdf.open(target, attempt_recovery=False) as doc:
            assert not doc.check_pdf_syntax()
        with pymupdf.open(target) as doc:
            lines = [line for page in doc for line in page.get_text().splitlines()]
            assert [line.rstrip() for line in lines[:len(opening)]] == opening, lines[:len(opening)]
            if width < 148:
                page = doc[0]
                [glyph] = [char for block in page.get_text("rawdict")["blocks"] for line in block["lines"]
                           for span in line["spans"] for char in span["chars"] if char["c"] == "\u2010"]
                hyphen = pymupdf.Rect(glyph["bbox"])
                assert hyphen.width > 0 and any(link["from"].intersects(hyphen) for link in page.get_links())
                assert hyphen.x1 < page.rect.width - 15 * 72 / 25.4
            else:
                assert not any("\u2010" in line for line in lines)
            assert any("Alpha\u00a0Beta" in line for line in lines)
            assert any("Alpha\u2011Beta" in line for line in lines)
            payload = "".join(lines).replace(" ", "")
            assert url in payload and "cafe\u0301" * 8 + "\U0001f600" in payload
            assert payload.endswith("terminal")
    assert source.read_bytes() == original


def verify_section_breaks(initial, output, export):
    source = output / "section-level.fb2"
    source.write_bytes(initial.split(b"<body>", 1)[0] + (
        '<body><section><title><p>Часть первая</p></title>'
        '<section><title><p>Глава первая</p></title><p>Первый текст.</p></section>'
        '<section><title><p>Глава вторая</p></title>'
        '<section><title><p>Подраздел</p></title><p>Глубокий текст.</p></section>'
        '</section></section>'
        '<section><title><p>Часть вторая</p></title><p>Попутный текст.</p></section>'
        '<section><title><p>Часть третья</p></title>'
        '<section><title><p>Глава третья</p></title><p>Последний текст.</p></section>'
        '</section></body></FictionBook>'
    ).encode("utf-8"))
    original = source.read_bytes()
    for mode, expected in (
        ("none", [2, 2, 2, 2, 2, 2, 2]),
        ("page", [2, 2, 3, 3, 3, 4, 4]),
        ("recto", [3, 3, 5, 5, 5, 7, 7]),
    ):
        target = output / f"section-level-{mode}.pdf"
        result = export(target, "--set", f"export-pdf.ChapterBreak={mode}",
                        "--set", "export-pdf.ChapterBreakLevel=2", "--set", "export-pdf.IncludeTitlePage=1",
                        "--set", "export-pdf.PageNumberStart=8", source=source)
        if result.returncode:
            raise RuntimeError((result.stdout + result.stderr).decode("utf-8", errors="replace"))
        with pymupdf.open(target) as doc:
            headings = doc.get_toc()
            assert [row[0] for row in headings] == [1, 2, 2, 3, 1, 1, 2], headings
            assert [row[2] for row in headings] == expected, (mode, headings)
            if mode == "recto":
                assert all(not doc[index].get_text().strip() for index in (1, 3, 5))
            assert len(doc) == expected[-1]
        assert source.read_bytes() == original
    for level in ("0", "13", "1.5"):
        assert export(target, "--set", f"export-pdf.ChapterBreakLevel={level}", source=source).returncode == 5
    return expected


def verify_footnotes(initial, output, export):
    head = initial.split(b"<body>", 1)[0].replace(
        b"<FictionBook ", b'<FictionBook xmlns:l="http://www.w3.org/1999/xlink" ')
    notes = (
        '<body name="notes"><section id="sh"><p>Короткая сноска.</p></section>'
        '<section id="lo"><p>Начало длинной сноски.</p>'
        + "".join(f"<p>Подробность сноски {i:03d}.</p>" for i in range(52))
        + '<p>Конец длинной сноски.</p></section></body>'
    )
    text = (
        '<body><section id="a"><title><p>Глава со сносками</p></title>'
        + "".join(f"<p>Основная фраза {i:03d}.</p>" for i in range(12))
        + '<table><tr><td>Маркер в таблице <a type="note" l:href="#sh">20</a>.</td></tr></table>'
        '<p>Маркер длинной сноски <a type="note" l:href="#lo">[35]</a>.</p>'
        + "".join(f"<p>Основная фраза {i:03d}.</p>" for i in range(12, 39))
        + '</section><section id="b"><title><p>Следующая глава</p></title>'
        '<p>Повторный маркер <a type="note" l:href="#lo">35</a>.</p></section></body>'
    )
    source = output / "footnotes.fb2"
    original = head + (text + notes + "</FictionBook>").encode("utf-8")
    source.write_bytes(original)
    target = output / "footnotes.pdf"
    switches = ("--set", "export-pdf.PagePreset=a6", "--set", "export-pdf.NotesMode=footnotes",
                "--set", "export-pdf.ChapterBreak=recto", "--set", "export-pdf.IncludeToc=1",
                "--set", "export-pdf.IncludePageNumbers=1")
    result = export(target, *switches, source=source)
    if result.returncode:
        raise RuntimeError((result.stdout + result.stderr).decode("utf-8", errors="replace"))
    with pikepdf.open(target, attempt_recovery=False) as doc:
        assert not doc.check_pdf_syntax()
    with pymupdf.open(target) as doc:
        def find_page(phrase):
            return next(page for page in doc if page.search_for(phrase))

        def rule(page):
            paths = [path for path in page.get_drawings()
                     if path["width"] and abs(path["width"] - 0.45) < 0.001
                     and len(path["items"]) == 1 and path["items"][0][0] == "l"
                     and 45 < path["rect"].width < 60 and path["rect"].height < 0.01]
            assert len(paths) == 1
            return paths[0]["rect"].y0

        for marker, note in (("Маркер в таблице", "Короткая сноска."),
                             ("Маркер длинной сноски", "Начало длинной сноски.")):
            page = find_page(marker)
            assert find_page(note).number == page.number
            separator = rule(page)
            assert max(rect.y1 for rect in page.search_for(marker)) < separator
            assert min(rect.y0 for rect in page.search_for(note)) > separator
            backlinks = [link for link in page.get_links()
                         if link["from"].y0 > separator and link["page"] == page.number]
            assert any(abs(link["to"].y - page.search_for(marker)[0].y0) < 16 for link in backlinks)

        first = find_page("Начало длинной сноски.")
        final = find_page("Конец длинной сноски.")
        assert final.number > first.number + 1
        repeat = find_page("Повторный маркер")
        assert any(link["page"] == first.number for link in repeat.get_links())
        assert find_page("Следующая глава").number % 2 == 0
        contents = " ".join(" ".join(page.get_text().split()) for page in doc)
        assert contents.count("Короткая сноска.") == contents.count("Начало длинной сноски.") == 1
        assert all(contents.count(f"Подробность сноски {i:03d}.") == 1 for i in range(52))
        for i in range(first.number + 1, final.number + 1):
            page = doc[i]
            separator = rule(page)
            assert page.search_for("[2] — продолжение")
            assert all(rect.y1 < separator for rect in page.search_for("Основная фраза"))
            assert all(rect.y0 > separator for rect in page.search_for("Подробность сноски"))
            assert all(rect.y1 < page.rect.height - 18 * 72 / 25.4
                       for rect in page.search_for("Подробность сноски"))
        continued = final.number - first.number

    previous = target.read_bytes()
    graphic = output / "footnotes-graphic.fb2"
    graphic.write_bytes(original.replace("Короткая сноска.</p>".encode(),
                                         'Короткая сноска.</p><table><tr><td>Ячейка</td></tr></table>'.encode()))
    result = export(target, *switches, source=graphic)
    assert result.returncode == 5 and b"Select endnotes to print it" in result.stderr
    assert target.read_bytes() == previous
    return continued


def verify_endnotes(initial, output, export):
    source = output / "endnotes.fb2"
    head = initial.split(b"<body>", 1)[0].replace(
        b"<FictionBook ", b'<FictionBook xmlns:l="http://www.w3.org/1999/xlink" ')
    notes = (
        '<body name="notes"><title><p>Авторские примечания</p></title>'
        '<section id="note-a"><title><p>[71]</p></title><p>Начало длинного примечания.</p>'
        + "".join(f"<p>Продолжение примечания {i:03d}.</p>" for i in range(45))
        + '<p>Последняя строка примечания. <a type="note" l:href="#note-c">15</a></p></section>'
        '<section id="note-b"><title><p>[99]</p></title><p>Короткое примечание.</p>'
        '<table><tr><td>Таблица примечания.</td><td>Правая ячейка.</td></tr></table></section>'
        '<section id="note-c"><title><p>[15]</p></title><p>Связанное примечание. '
        '<a type="note" l:href="#note-a">71</a></p></section>'
        '<section id="unused-note"><p>Непроцитированное примечание.</p></section></body>'
    )
    body = (
        '<body><section id="chapter"><title><p>Основная глава</p></title>'
        '<table><tr><td>Первое упоминание <a type="note" l:href="#note-b">99</a>.</td></tr></table>'
        '<p><a type="note" l:href="#note-b">[99]</a> Повторное упоминание.</p>'
        '<p><a type="note" l:href="#note-a">Пояснение</a> перед концом главы.</p>'
        '<p><a l:href="#note-a">Обычная ссылка</a> на примечание.</p>'
        '<p><a type="note" l:href="#chapter">Ссылка на главу</a> и '
        '<a type="note" l:href="#comment">Комментарий</a>.</p>'
        '<p>Последняя строка главы.</p></section></body>'
    )
    comments = '<body name="comments"><section id="comment"><p>Текст комментария.</p></section></body>'
    source.write_bytes(head + (notes + body + comments + "</FictionBook>").encode("utf-8"))
    target = output / "endnotes.pdf"
    result = export(target, "--set", "export-pdf.PagePreset=a6", "--set", "export-pdf.NotesMode=endnotes",
                    source=source)
    if result.returncode:
        raise RuntimeError((result.stdout + result.stderr).decode("utf-8", errors="replace"))
    with pikepdf.open(target, attempt_recovery=False) as doc:
        assert not doc.check_pdf_syntax()
    with pymupdf.open(target) as doc:
        text = " ".join(" ".join(page.get_text().split()) for page in doc)
        assert text.index("Последняя строка главы.") < text.index("Короткое примечание.")
        assert text.index("Короткое примечание.") < text.index("Начало длинного примечания.")
        assert text.index("Последняя строка примечания.") < text.index("Текст комментария.")
        assert "[71]" not in text and "[99]" not in text and "[15]" not in text
        assert text.count("[1]") == 3 and text.count("[2]") == 3 and text.count("[3]") == 2
        assert "Пояснение [2]" in text
        for phrase in ("Таблица примечания.", "Короткое примечание.", "Начало длинного примечания.",
                       "Непроцитированное примечание.", "Текст комментария.", "Связанное примечание."):
            assert text.count(phrase) == 1
        assert all(text.count(f"Продолжение примечания {i:03d}.") == 1 for i in range(45))

        def find_page(phrase):
            return next(page for page in doc if page.search_for(phrase))

        first = find_page("Первое упоминание")
        repeated = find_page("Повторное упоминание.")
        note = find_page("Короткое примечание.")
        long_note = find_page("Начало длинного примечания.")
        long_end = find_page("Последняя строка примечания.")
        assert long_end.number > long_note.number
        forward = [link for index in {first.number, repeated.number} for link in doc[index].get_links()
                   if link["kind"] == pymupdf.LINK_GOTO and link["page"] == note.number
                   and any(link["from"].intersects(rect) for rect in doc[index].search_for("[1]"))]
        assert len({(link["from"].y0, link["to"].y) for link in forward}) == 2
        assert len({link["to"].y for link in forward}) == 1
        [marker] = note.search_for("[1]")
        [back] = [link for link in note.get_links()
                  if link["page"] == first.number and link["from"].intersects(marker)]
        assert abs(back["to"].y - first.search_for("Первое упоминание")[0].y0) < 16
        assert any(link["page"] == long_note.number for link in find_page("Обычная ссылка").get_links())
        assert any(link["page"] == find_page("Текст комментария.").number
                   for link in find_page("Комментарий").get_links())
        related = find_page("Связанное примечание.")
        [reference] = [link for link in related.get_links() if link["page"] == long_note.number]
        assert any(reference["from"].intersects(rect) for rect in related.search_for("[2]"))
        return {"shortNotePage": note.number + 1, "longNotePages": long_end.number - long_note.number + 1}


def verify_navigation(initial, output, export):
    source = output / "navigation.fb2"
    cover = BytesIO()
    Image.new("RGB", (640, 960), (100, 156, 190)).save(cover, format="PNG")
    head = initial.split(b"<body>", 1)[0].replace(
        b"<FictionBook ", b'<FictionBook xmlns:l="http://www.w3.org/1999/xlink" ')
    head = head.replace(b"<lang>ru</lang>", b'<coverpage><image l:href="#cover"/></coverpage><lang>ru</lang>')
    chapters = []
    for number in range(1, 27):
        title = f"Глава {number:02d} с названием для печатного оглавления"
        tail_title = "<p>Продолжение названия</p>" if number == 1 else ""
        content = ('<section><title><p>Вложенный раздел</p></title><p>Текст подраздела.</p></section>'
                   if number == 26 else '<p>Основной текст главы.</p>')
        chapters.append(f'<section><title><p>{title}</p>{tail_title}</title>{content}</section>')
    tail = (b'<binary id="cover" content-type="image/png">' + b64encode(cover.getvalue()) +
            b'</binary></FictionBook>')
    source.write_bytes(head + b"<body>" + "".join(chapters).encode("utf-8") + b"</body>" + tail)
    target = output / "navigation.pdf"
    options = ("--set", "export-pdf.PagePreset=a6", "--set", "export-pdf.ChapterBreak=recto",
               "--set", "export-pdf.IncludeCover=true", "--set", "export-pdf.IncludeTitlePage=1",
               "--set", "export-pdf.IncludeToc=1", "--set", "export-pdf.TocDepth=1",
               "--set", "export-pdf.IncludePageNumbers=1", "--set", "export-pdf.PageNumberStart=95",
               "--set", "export-pdf.PageNumberPosition=bottom-outer")
    result = export(target, *options, source=source)
    if result.returncode:
        raise RuntimeError((result.stdout + result.stderr).decode("utf-8", errors="replace"))
    with pikepdf.open(target, attempt_recovery=False) as doc:
        assert not doc.check_pdf_syntax()
    with pymupdf.open(target) as doc:
        toc = doc.get_toc()
        assert len(toc) == 27 and [row[0] for row in toc].count(2) == 1
        assert toc[0][1].endswith(" Продолжение названия")
        assert toc[-1][1] == "Вложенный раздел"
        chapter_pages = [row[2] - 1 for row in toc if row[0] == 1]
        assert all(i % 2 == 0 for i in chapter_pages)
        assert doc[0].get_images() and not doc[0].get_text().strip()
        assert "Текст для печати" in " ".join(doc[1].get_text().split()) and "Fixture" in doc[1].get_text()
        assert "Оглавление" in doc[2].get_text()
        contents = [page for page in doc if page.number < chapter_pages[0] and page.get_links()]
        assert len(contents) >= 2
        assert "Продолжение названия" in " ".join(contents[0].get_text().split())
        linked, right_edges = set(), []
        for page in contents:
            for link in page.get_links():
                assert link["kind"] == pymupdf.LINK_GOTO and link["page"] in chapter_pages
                label = str(link["page"] - 2 + 95)
                for word in page.get_text("words"):
                    if word[4] == label and link["from"].intersects(pymupdf.Rect(word[:4])):
                        linked.add(link["page"])
                        right_edges.append(word[2] if page.number % 2 == 0 else word[2] + 8 * 72 / 25.4)
        assert linked == set(chapter_pages)
        assert max(right_edges) - min(right_edges) < 2
        assert all(page.get_drawings() for page in contents)
        blank = []
        for page in doc:
            words = [word for word in page.get_text("words") if word[1] > page.rect.height - 18 * 72 / 25.4]
            if page.number < 2 or not page.get_text().strip():
                assert not words
                if page.number >= 2:
                    blank.append(page.number)
                continue
            [folio] = words
            assert folio[4] == str(page.number - 2 + 95)
            assert (folio[0] > page.rect.width / 2) == (page.number % 2 == 0)
        assert blank
        contents_pages = len(contents)

    top = output / "navigation-top.pdf"
    export(top, "--set", "export-pdf.IncludePageNumbers=1", "--set", "export-pdf.PageNumberPosition=top-center",
           "--set", "export-pdf.PageNumberStart=8").check_returncode()
    with pymupdf.open(top) as doc:
        [folio] = [word for word in doc[0].get_text("words") if word[3] < 18 * 72 / 25.4]
        assert folio[4] == "8"
        assert abs((folio[0] + folio[2]) / 2 - doc[0].rect.width / 2) < 15
    title_only = output / "navigation-custom.pdf"
    export(title_only, "--set", "export-pdf.IncludeToc=1",
           "--set", "export-pdf.IncludeBookmarks=0",
           "--set", "export-pdf.TocTitle=Список глав").check_returncode()
    with pymupdf.open(title_only) as doc:
        assert not doc.get_toc() and "Список глав" in doc[0].get_text()
        links = doc[0].get_links()
        assert len(links) == 2 and all(link["kind"] == pymupdf.LINK_GOTO for link in links)
        for link, heading in zip(links, ("Первая глава", "Вторая глава")):
            assert doc[link["page"]].search_for(heading)
    before = top.read_bytes()
    result = export(top, "--set", "export-pdf.IncludePageNumbers=1", "--set", "export-pdf.BottomMarginMm=1")
    assert result.returncode == 5 and b"margin is too small" in result.stderr
    assert top.read_bytes() == before
    return contents_pages


def verify_links(initial, output, export):
    source = output / "links.fb2"
    book = initial.replace(b"<FictionBook ", b'<FictionBook xmlns:l="http://www.w3.org/1999/xlink" ')
    references = (
        '<p><a l:href="#second"><strong>Вторая глава по ссылке</strong></a> затем обычный текст.</p>'
        '<p><a l:href="https://example.test/задача?q=O\'Reilly">'
        + "Связанный текст на нескольких строках. " * 24
        + '</a> Последнее слово.</p>'
        '<p><a l:href="#ячейка">Ссылка на ячейку</a> и '
        '<a l:href="mailto:book@example.test">Почта</a>.</p>'
        '<p><a l:href="#note-1" type="note">Знак примечания</a> и '
        '<a l:href="#unknown">Утерянная цель</a>, '
        '<a l:href="javascript:invalid">Неподдерживаемая схема</a>, '
        '<a l:href="https://:80/">Повреждённый адрес</a>, '
        '<a l:href="#duplicate">Неоднозначная цель</a>.</p>'
        '<p id="duplicate">Первый дубликат.</p><p id="duplicate">Второй дубликат.</p>'
    )
    book = book.replace(b"<poem>", references.encode("utf-8") + b"<poem>")
    cell = ('<table><tr><td>Левый столбец</td><td id="ячейка">'
            '<a l:href="#first">Целевая ячейка</a></td></tr></table>')
    book = book.replace(b"</section>\r\n</body>", cell.encode("utf-8") + b"</section>\r\n</body>")
    if b'id="duplicate"' not in book or 'id="ячейка"'.encode() not in book:
        raise ValueError("Unexpected CLI fixture layout")
    notes = '<body name="notes"><section id="note-1"><p>Текст примечания.</p></section></body>'
    source.write_bytes(book.replace(b"</FictionBook>", notes.encode("utf-8") + b"</FictionBook>"))

    def render(name, *switches):
        destination = output / f"{name}.pdf"
        result = export(destination, "--detailed", "--set", "export-pdf.ChapterBreak=recto",
                        "--set", "export-pdf.PagePreset=a6", *switches, source=source)
        if result.returncode != 1 or b"Invalid or unsupported link destinations left as text: 4" not in result.stdout:
            raise RuntimeError((result.stdout + result.stderr).decode("utf-8", errors="replace"))
        with pikepdf.open(destination, attempt_recovery=False) as doc:
            assert not doc.check_pdf_syntax()
        return destination

    active = render("links-active")
    with pymupdf.open(active) as doc:
        annotations = [(page, link) for page in doc for link in page.get_links()]

        def find_link(label):
            matches = [link for page, link in annotations
                       if any(link["from"].intersects(rect) for rect in page.search_for(label))]
            assert matches, label
            return matches[0]

        def assert_target(label, destination):
            link = find_link(label)
            assert link["kind"] == pymupdf.LINK_GOTO
            [rect] = doc[link["page"]].search_for(destination)
            assert 0 < rect.y0 - link["to"].y < 15
            return link

        chapter = assert_target("Вторая глава по ссылке", "Вторая глава")
        assert chapter["page"] % 2 == 0
        table = assert_target("Ссылка на ячейку", "Целевая ячейка")
        assert table["page"] == chapter["page"] and table["to"].x > doc[table["page"]].rect.width / 2 - 20
        assert assert_target("Целевая ячейка", "Первая глава")["page"] == 0
        assert_target("Знак примечания", "Текст примечания.")
        expected_uri = "https://example.test/%D0%B7%D0%B0%D0%B4%D0%B0%D1%87%D0%B0?q=O%27Reilly"
        external = [(page, link) for page, link in annotations if link.get("uri") == expected_uri]
        assert len(external) >= 5
        assert len({page.number for page, _ in external}) >= 2
        for page, link in external:
            assert page.rect.contains(link["from"])
            assert all(not link["from"].intersects(rect) for rect in page.search_for("Последнее слово."))
        assert find_link("Почта")["uri"] == "mailto:book@example.test"
        text = "".join(page.get_text() for page in doc)
        assert text.count("Текст примечания.") == 1
        for label in ("Утерянная цель", "Неподдерживаемая схема", "Повреждённый адрес", "Неоднозначная цель"):
            assert not any(link["from"].intersects(rect) for page, link in annotations
                           for rect in page.search_for(label))

    without_bookmarks = render("links-no-bookmarks", "--set", "export-pdf.IncludeBookmarks=false")
    with pymupdf.open(without_bookmarks) as doc:
        annotations = [link for page in doc for link in page.get_links()]
        assert not doc.get_toc()
        assert sum(link.get("uri") == expected_uri for link in annotations) == len(external)
        assert sum(link["kind"] == pymupdf.LINK_GOTO for link in annotations) == 4

    text_only = render("links-text", "--set", "export-pdf.ExternalLinks=text")
    with pymupdf.open(text_only) as doc:
        assert doc.get_toc()
        annotations = [link for page in doc for link in page.get_links()]
        assert len(annotations) == 4 and all(link["kind"] == pymupdf.LINK_GOTO for link in annotations)
        assert "Последнее слово." in " ".join(" ".join(page.get_text().split()) for page in doc)
    return len(external)


def verify_images(initial, output, export):
    png = Image.new("RGBA", (128, 64), (0, 0, 0, 0))
    ImageDraw.Draw(png).rectangle((0, 0, 62, 63), fill=(200, 30, 80, 120))
    jpeg = Image.new("RGB", (2000, 1000), (40, 90, 150))
    ImageDraw.Draw(jpeg).rectangle((200, 200, 1800, 800), fill=(175, 140, 50))
    gif = Image.new("P", (80, 40))
    gif.putpalette([0, 0, 0, 20, 200, 60] + [0, 0, 0] * 254)
    ImageDraw.Draw(gif).rectangle((0, 0, 39, 39), fill=1)
    gif.info["transparency"] = 0
    bmp = Image.new("RGB", (64, 48), (35, 155, 210))
    image_bytes = {}
    for kind, picture in (("png", png), ("jpeg", jpeg), ("gif", gif), ("bmp", bmp)):
        encoded = BytesIO()
        picture.save(encoded, format=kind.upper())
        image_bytes[kind] = encoded.getvalue()
    binaries = b"".join(
        f'<binary id="{kind}" content-type="image/{kind}">'.encode() + b64encode(data) + b"</binary>"
        for kind, data in image_bytes.items()
    )
    binaries += b'<binary id="unused" content-type="image/png">*malformed unused*</binary>'
    book = initial.replace(b"<FictionBook ", b'<FictionBook xmlns:l="http://www.w3.org/1999/xlink" ')
    book = book.replace(b"<lang>ru</lang>", b'<coverpage><image l:href="#png"/></coverpage><lang>ru</lang>')
    book = book.replace(b"<poem>", '<image l:href="#png" title="Подпись к PNG"/>'
                        '<image l:href="#jpeg" title="Подпись к JPEG"/>'
                        '<image l:href="#gif" title="Подпись к GIF"/>'
                        '<image l:href="#bmp" title="Подпись к BMP"/><poem>'.encode())
    book = book.replace(b"</FictionBook>", binaries + b"</FictionBook>")
    source = output / "images.fb2"
    source.write_bytes(book)

    def render(name, *switches):
        destination = output / f"{name}.pdf"
        result = export(destination, "--detailed", *switches, source=source)
        if result.returncode != 1 or b"Effective image resolution below 150 DPI: png" not in result.stdout:
            raise RuntimeError((result.stdout + result.stderr).decode("utf-8", errors="replace"))
        with pikepdf.open(destination, attempt_recovery=False) as doc:
            assert not doc.check_pdf_syntax()
        return destination

    original = render("images-original")
    with pymupdf.open(original) as doc:
        found = [(page, item) for page in doc for item in page.get_images(full=True)]
        pngs = [(page, item) for page, item in found if item[2:4] == (128, 64)]
        photos = [(page, item) for page, item in found if item[2:4] == (2000, 1000)]
        [gif_item] = [item for _, item in found if item[2:4] == (80, 40)]
        [bmp_item] = [item for _, item in found if item[2:4] == (64, 48)]
        assert len(pngs) == len(photos) == 1
        assert pngs[0][1][1] > 0
        assert gif_item[1] > 0 and bmp_item[1] == 0
        assert pymupdf.Pixmap(doc, gif_item[1]).pixel(0, 0) == (255,)
        assert pymupdf.Pixmap(doc, gif_item[1]).pixel(79, 0) == (0,)
        assert pymupdf.Pixmap(doc, bmp_item[0]).pixel(0, 0) == (35, 155, 210)
        for (page, item), caption in zip((pngs[0], photos[0]), ("Подпись к PNG", "Подпись к JPEG")):
            [rect] = page.get_image_rects(item[0])
            assert page.rect.contains(rect) and abs(rect.width / rect.height - 2) < 0.01
            [label] = page.search_for(caption)
            assert label.y0 >= rect.y1 and label.y0 - rect.y1 < 16
    with pikepdf.open(original) as doc:
        photos = [image for page in doc.pages for image in page.get_images().values()
                  if image.Width == 2000]
        assert len(photos) == 1 and photos[0].Filter == pikepdf.Name.DCTDecode
        assert photos[0].read_raw_bytes() == image_bytes["jpeg"]

    count = {}
    for quality, dpi in (("print", 300), ("balanced", 180)):
        target = render(f"images-{quality}", "--set", f"export-pdf.ImageQuality={quality}",
                        "--set", "export-pdf.ImageWhiteBackground=1", "--set", "export-pdf.ImageGrayscale=1")
        with pymupdf.open(target) as doc:
            found = [(page, item) for page in doc for item in page.get_images(full=True)]
            assert all(item[1] == 0 for _, item in found)
            page, photo = max(found, key=lambda pair: pair[1][2])
            [rect] = page.get_image_rects(photo[0])
            effective = photo[2] * 72 / rect.width
            assert dpi - 2 < effective <= dpi + 0.01
            assert photo[2] < 2000
            pixmap = pymupdf.Pixmap(doc, photo[0])
            assert len(set(pixmap.pixel(0, 0))) == 1
            count[quality] = photo[2]
    assert count["print"] > count["balanced"]

    cover = render("images-cover", "--set", "export-pdf.IncludeCover=true")
    with pymupdf.open(cover) as doc:
        assert not doc[0].get_text().strip() and doc[0].get_images()
        assert doc.get_toc()[0][2] == 2
        assert sum(len(page.get_images()) for page in doc) >= 3

    tall = BytesIO()
    Image.new("RGB", (200, 2000), (50, 90, 150)).save(tall, format="PNG")
    tall_source = output / "images-tall.fb2"
    tall_source.write_bytes(
        book.replace(b"</title>", '</title><image l:href="#tall" title="Высокий рисунок"/>'.encode(), 1)
        .replace(b"</FictionBook>", b'<binary id="tall" content-type="image/png">' +
                 b64encode(tall.getvalue()) + b"</binary></FictionBook>")
    )
    tall_pdf = output / "images-tall.pdf"
    result = export(tall_pdf, source=tall_source)
    if result.returncode != 1:
        raise RuntimeError((result.stdout + result.stderr).decode("utf-8", errors="replace"))
    with pymupdf.open(tall_pdf) as doc:
        assert "Первая глава" in doc[0].get_text()
        assert "Высокий рисунок" in doc[0].get_text()
        [tall_image] = [item for item in doc[0].get_images() if item[2:4] == (200, 2000)]
        [rect] = doc[0].get_image_rects(tall_image[0])
        assert doc[0].rect.contains(rect) and abs(rect.height / rect.width - 10) < 0.02

    previous = original.read_bytes()
    wide = BytesIO()
    Image.new("RGB", (16385, 1)).save(wide, format="PNG")
    animated = BytesIO()
    gif.save(animated, format="GIF", save_all=True,
             append_images=[Image.new("RGB", gif.size, (25, 50, 100))], duration=100)
    for name, old, new, diagnostic in (
        ("bad-mime", b'content-type="image/png"', b'content-type="image/jpeg"', b"damaged"),
        ("remote-image", b'l:href="#jpeg"', b'l:href="https://invalid.invalid/test.jpg"', b"embedded FB2 image"),
        ("invalid-base64", b64encode(image_bytes["png"]), b"bogus!", b"damaged"),
        ("too-wide", b64encode(image_bytes["png"]), b64encode(wide.getvalue()), b"image size limit"),
        ("animated-gif", b64encode(image_bytes["gif"]), b64encode(animated.getvalue()), b"animated GIF"),
    ):
        changed = output / f"images-{name}.fb2"
        changed.write_bytes(book.replace(old, new, 1))
        result = export(original, source=changed)
        assert result.returncode == 5 and diagnostic in result.stderr
        assert original.read_bytes() == previous
    return count


def verify_metadata(initial, output, export):
    head, tail = initial.split(b"<title-info>", 1)
    _, body = tail.split(b"</title-info>", 1)
    title_info = (
        "<title-info><genre>nonf_publicism</genre>"
        "<author><first-name> Лев </first-name><middle-name>Николаевич</middle-name>"
        "<last-name>Толстой</last-name><nickname>Unused nickname</nickname></author>"
        "<author><nickname>Émile</nickname></author>"
        "<book-title>Тестовая книга — café</book-title>"
        "<annotation><p>Первый <emphasis>абзац</emphasis>.</p>"
        "<p>Второй <strikethrough>абзац</strikethrough>.</p></annotation>"
        "<keywords>книга, поиск, 😀</keywords><lang>ru</lang></title-info>"
    )
    source = output / "metadata.fb2"
    source.write_bytes(head + title_info.encode("utf-8") + body)
    expected = {
        "/Title": "Тестовая книга — café",
        "/Author": "Лев Николаевич Толстой, Émile",
        "/Subject": "Первый абзац. Второй абзац.",
        "/Keywords": "книга, поиск, 😀",
    }
    for include_title in (False, True):
        destination = output / f"metadata-title-{int(include_title)}.pdf"
        result = export(destination, "--set", f"export-pdf.IncludeTitlePage={int(include_title)}", source=source)
        if result.returncode:
            raise RuntimeError((result.stdout + result.stderr).decode("utf-8", errors="replace"))
        with pikepdf.open(destination, attempt_recovery=False) as doc:
            assert not doc.check_pdf_syntax()
            assert {key: str(doc.docinfo[key]) for key in expected} == expected
        with pymupdf.open(destination) as doc:
            text = " ".join(doc[0].get_text().split())
            assert (expected["/Title"] in text and expected["/Author"] in text) == include_title
            assert expected["/Subject"] not in text
    return list(expected)


def verify_printed_front_matter(initial, output, export):
    head, tail = initial.split(b"<title-info>", 1)
    _, body = tail.split(b"</title-info>", 1)
    paragraphs = "".join(f"<p>Строка аннотации {i:03d}.</p>" for i in range(52))
    title_info = (
        "<title-info><genre>nonf_publicism</genre><author><nickname>Автор книги</nickname></author>"
        "<book-title>Титульная книга</book-title><annotation>"
        "<p>Краткое <emphasis>описание книги</emphasis>.</p>" + paragraphs +
        "</annotation><lang>ru</lang><sequence name='Основная серия' number='2'>"
        "<sequence name='Подсерия' number='4'/></sequence></title-info>"
    )
    publishing = (
        "<publish-info><book-name>Название издания</book-name><publisher>Издатель</publisher>"
        "<city>Город</city><year>2025</year><isbn>978-1-0000-0000-1</isbn>"
        "<sequence name='Основная серия' number='2'/><sequence name='Издательская серия'/>"
        "</publish-info>"
    )
    source = output / "front-matter.fb2"
    source.write_bytes(head + title_info.encode("utf-8") +
                       body.replace(b"</description>", publishing.encode("utf-8") + b"</description>", 1))
    destination = output / "front-matter.pdf"
    result = export(destination, "--set", "export-pdf.ChapterBreak=recto",
                    "--set", "export-pdf.IncludeTitlePage=1", "--set", "export-pdf.IncludeAnnotation=1",
                    "--set", "export-pdf.IncludeSeries=1", "--set", "export-pdf.IncludePublicationInfo=1",
                    "--set", "export-pdf.IncludeToc=1", "--set", "export-pdf.IncludePageNumbers=1", source=source)
    if result.returncode:
        raise RuntimeError((result.stdout + result.stderr).decode("utf-8", errors="replace"))
    with pikepdf.open(destination, attempt_recovery=False) as doc:
        assert not doc.check_pdf_syntax()
    with pymupdf.open(destination) as doc:
        pages = [" ".join(page.get_text().split()) for page in doc]
        assert "Оглавление" in pages[1] and "Аннотация" in pages[2]
        for field in ("Титульная книга", "Автор книги", "Основная серия (2)", "Подсерия (4)",
                      "Издательская серия", "Название издания", "Издатель, Город, 2025", "ISBN 978-1-0000-0000-1"):
            assert pages[0].count(field) == 1, (field, pages[0])
        outline = doc.get_toc()
        assert [row[1] for row in outline] == ["Первая глава", "Вторая глава"]
        first_chapter = outline[0][2]
        assert first_chapter > 4 and first_chapter % 2 == 1
        abstract_pages = pages[2:first_chapter - 1]
        assert "Краткое описание книги." in abstract_pages[0]
        assert len([page for page in abstract_pages if "Строка аннотации" in page]) > 1
        assert all(" ".join(abstract_pages).count(f"Строка аннотации {i:03d}.") == 1 for i in range(52))
        assert "Строка аннотации" not in " ".join(pages[first_chapter - 1:])
        assert not any(word[4].isdigit() for word in doc[0].get_text("words")
                       if word[1] > doc[0].rect.height - 35)
        assert any(word[4].isdigit() for word in doc[1].get_text("words") if word[1] > doc[1].rect.height - 35)
    return first_chapter


def verify_localized_reports(cli, fixture, output):
    output.mkdir(parents=True, exist_ok=True)
    languages = ("en-US", "ru-RU", "uk-UA", "de-DE", "fr-FR", "es-ES", "it-IT", "pl-PL", "pt-PT", "nl-NL", "cs-CZ", "bg-BG")
    head = fixture.read_bytes().split(b"<body>", 1)[0].replace(
        b"<FictionBook ", b'<FictionBook xmlns:l="http://www.w3.org/1999/xlink" ')
    png = BytesIO()
    Image.new("RGB", (40, 30), (40, 80, 120)).save(png, format="PNG")
    original = (head + b'<body><section><p><a l:href="#missing">Missing target</a>.</p>'
                b'<image l:href="#small"/></section></body><binary id="small" content-type="image/png">'
                + b64encode(png.getvalue()) + b"</binary></FictionBook>")
    source = output / "warnings.fb2"
    source.write_bytes(original)
    code = output / "code.fb2"
    code.write_bytes(head + b"<body><section><p><code>sample(42)</code></p></section></body></FictionBook>")
    image = output / "image-unsupported.fb2"
    image.write_bytes(original.replace(b'content-type="image/png"', b'content-type="image/webp"'))
    findings = []
    for locale in languages:
        localized = output / locale
        localized.mkdir()
        strings = json.loads((cli.parent / "Lang" / locale / "fbe.json").read_text(encoding="utf-8-sig"))["strings"]
        environment = dict(environ, FBE_NEXT_UI_LOCALE=locale)

        def export_book(name, path, *settings):
            target = localized / f"{name}.pdf"
            report = localized / f"{name}.json"
            result = subprocess.run([cli, "export", path, "--format", "pdf", "--output-file", target,
                                     "--report", report, *settings], cwd=localized, env=environment,
                                    capture_output=True, timeout=30)
            [job] = json.loads(report.read_text(encoding="utf-8-sig"))["jobs"]
            return result.returncode, job["message"], target

        missing = ("Missing FBE fixture e2b7", "Missing FBE heading e2b7", "Missing FBE note e2b7")
        for name, input_file, options, families in (
            ("invalid_profile", fixture, ("PagePreset=bad",), ()),
            ("font_missing", fixture, (f"BodyFontFamily={missing[0]}", f"HeadingFontFamily={missing[1]}",
                                       f"QuoteFontFamily={missing[1]}", f"FootnoteFontFamily={missing[2]}"), missing),
            ("code_font", code, ("CodeFontFamily=Segoe UI",), ("Segoe UI",)),
            ("image_unsupported", image, (), ()),
        ):
            settings = [argument for option in options for argument in ("--set", f"export-pdf.{option}")]
            status, message, target = export_book(name, input_file, *settings)
            expected = strings[f"fbe.export_pdf.report.{name}"]
            if families:
                expected += " " + ", ".join(families)
            assert status == 5 and not target.exists() and expected in message, (locale, message)
        status, message, target = export_book("warnings", source)
        assert status == 1 and target.is_file(), (locale, message)
        assert strings["fbe.export_pdf.report.image_resolution"] + ": small" in message, (locale, message)
        assert strings["fbe.export_pdf.report.link_target"] + ": 1" in message, (locale, message)
        with pikepdf.open(target, attempt_recovery=False) as doc:
            assert doc.pages and not doc.check_pdf_syntax()
        findings.append({"locale": locale, "reports": 5})
    assert source.read_bytes() == original
    return findings


def verify(cli, fixture, output, runtime_lang=None):
    output.mkdir(parents=True)
    cli, fixture, output = cli.resolve(), fixture.resolve(), output.resolve()
    initial = fixture.read_bytes()
    runtime = output / "runtime"
    shutil.copytree(cli.parent / "Plugins", runtime / "Plugins")
    shutil.copy2(cli, runtime)
    for dependency in cli.parent.glob("*.dll"):
        shutil.copy2(dependency, runtime)
    (runtime / "portable.ini").write_text("[Portable]\nDataPath=ProfileA\n", encoding="ascii")
    cli = runtime / cli.name

    def run(*arguments, executable=cli):
        return subprocess.run([executable, *arguments], cwd=output, capture_output=True, timeout=30)

    def export(target, *settings, source=fixture, executable=cli):
        return run("export", source, "--format", "pdf", "--output-file", target, "--overwrite",
                   "--no-report", *settings, executable=executable)

    formats = run("--formats")
    formats.check_returncode()
    assert b"export pdf (.pdf)" in formats.stdout
    assert b"export epub (.epub)" in formats.stdout
    profile = output / "printing.json"
    profile.write_text(json.dumps({"schemaVersion": 1, "converters": {"export-pdf": {
        "PagePreset": "a5", "ChapterBreak": "recto", "BodyFontPt": 11.5,
    }}}), encoding="utf-8")
    sizes = {
        "a5": (148, 210), "a4": (210, 297), "a6": (105, 148), "b5": (176, 250),
        "letter": (215.9, 279.4), "6x9": (152.4, 228.6), "custom": (230.5, 160.25),
    }
    checks = []
    for preset, (width, height) in sizes.items():
        target = output / f"{preset}.pdf"
        switches = ("--set", f"export-pdf.PagePreset={preset}")
        if preset == "custom":
            switches += ("--set", "export-pdf.PageWidthMm=160.25",
                         "--set", "export-pdf.PageHeightMm=230.5", "--set", "export-pdf.Landscape=true")
        result = export(target, "--profile", profile, *switches)
        if result.returncode:
            raise RuntimeError((result.stdout + result.stderr).decode("utf-8", errors="replace"))
        with pikepdf.open(target, attempt_recovery=False) as doc:
            assert doc.pdf_version == "1.7" and not doc.check_pdf_syntax()
            assert len(doc.pages) == 3
            for page in doc.pages:
                assert abs(float(page.MediaBox[2]) - width * 72 / 25.4) <= 0.1
                assert abs(float(page.MediaBox[3]) - height * 72 / 25.4) <= 0.1
        with pymupdf.open(target) as doc:
            assert [row[1:] for row in doc.get_toc()] == [["Первая глава", 1], ["Вторая глава", 3]]
            assert "العربية" in doc[0].get_text()
            assert not doc[1].get_text().strip()
            assert "Последний абзац" in doc[2].get_text()
        checks.append({"preset": preset, "widthMm": width, "heightMm": height, "pages": 3})

    table = output / "table.fb2"
    table_pdf = output / "table.pdf"
    rows = "".join(f"<tr><td>REF-{i:03d}</td><td>Строка {i:03d}</td><td>{i:03d}</td></tr>"
                   for i in range(70))
    markup = (
        '<table><tr><th colspan="2" align="center">Табличный заголовок</th><th>Третья</th></tr>'
        '<tr><td rowspan="2" valign="bottom">Две строки</td><td>Верх</td><td>Правая</td></tr>'
        '<tr><td colspan="2">Общая правая</td></tr>'
        '<tr><td></td><td colspan="2">Текст переносится по ширине ячейки. '
        + 'Слова ' * 18 + '</td></tr>' + rows + '</table>'
    )
    table.write_bytes(initial.replace(b"<poem>", markup.encode("utf-8") + b"<poem>"))
    result = export(table_pdf, "--set", "export-pdf.PagePreset=a6", source=table)
    if result.returncode:
        raise RuntimeError((result.stdout + result.stderr).decode("utf-8", errors="replace"))
    with pikepdf.open(table_pdf, attempt_recovery=False) as doc:
        assert not doc.check_pdf_syntax()
    with pymupdf.open(table_pdf) as doc:
        pages = [page.get_text() for page in doc]
        text = "".join(pages)
        assert text.count("Две строки") == text.count("Общая правая") == 1
        assert any("Две строки" in page and "Общая правая" in page for page in pages)
        assert text.count("Слова") == 18
        assert all(text.count(f"REF-{i:03d}") == 1 for i in range(70))
        table_pages = [i for i, page in enumerate(pages) if "Табличный заголовок" in page]
        assert len(table_pages) >= 3
        for i in table_pages:
            page = doc[i]
            assert "REF-" in pages[i] or "Две строки" in pages[i]
            assert pages[i].count("Табличный заголовок") == 1
            boxes = [path["rect"] for path in page.get_drawings()]
            assert len(boxes) > 3
            assert all(page.rect.contains(box) for box in boxes)
        assert all("Табличный заголовок" in page for page in pages if "REF-" in page)
        checks.append({"tablePages": len(table_pages), "dataRows": 70})

    existing = output / "a5.pdf"
    previous = existing.read_bytes()
    invalid = output / "bad-table.fb2"
    invalid.write_bytes(initial.replace(b"<poem>", b'<table><tr><td>A</td><td rowspan="2">B</td></tr>'
                                        b'<tr><td colspan="2">Overlap</td></tr></table><poem>'))
    result = export(existing, source=invalid)
    assert result.returncode == 5 and b"invalid table grid" in result.stderr
    assert existing.read_bytes() == previous
    oversized = output / "oversized-row.fb2"
    long_row = "<table><tr><td>" + "Long cell text " * 1200 + "</td></tr></table>"
    oversized.write_bytes(initial.replace(b"<poem>", long_row.encode("ascii") + b"<poem>"))
    result = export(existing, "--set", "export-pdf.PagePreset=a6", source=oversized)
    assert result.returncode == 5 and b"does not fit the printable area" in result.stderr
    assert existing.read_bytes() == previous
    for option in ("PagePreset=no-such-preset", "TopMarginMm=9999", "TocDepth=0", "NotesMode=mistyped",
                   "BodyFontFamily=Nonexistent fixture font bf647d8e"):
        assert export(existing, "--set", f"export-pdf.{option}").returncode == 5
        assert existing.read_bytes() == previous
    assert fixture.read_bytes() == initial

    minimal = output / "without-pdf"
    (minimal / "Plugins").mkdir(parents=True)
    shutil.copy2(cli, minimal)
    shutil.copy2(runtime / "portable.ini", minimal)
    for name in ("plugins.json", "ExportEPUB.dll"):
        shutil.copy2(cli.parent / "Plugins" / name, minimal / "Plugins")
    missing = run("--formats", executable=minimal / cli.name)
    missing.check_returncode()
    assert b"export pdf (.pdf)" not in missing.stdout and b"export epub (.epub)" in missing.stdout
    no_cairo = output / "without-cairo"
    shutil.copytree(minimal, no_cairo)
    shutil.copy2(cli.parent / "Plugins" / "ExportPDF.dll", no_cairo / "Plugins")
    dependency = export(existing, executable=no_cairo / cli.name)
    assert dependency.returncode == 5 and b"A dependency of the conversion plug-in is missing" in dependency.stderr
    assert existing.read_bytes() == previous
    checks.append({"imageWidths": verify_images(initial, output, export)})
    checks.append({"wrappedLinkRegions": verify_links(initial, output, export)})
    verify_discretionary_hyphens(initial, output, export)
    checks.append({"discretionaryHyphens": "PASS"})
    checks.append({"contentsPages": verify_navigation(initial, output, export)})
    checks.append({"endnotes": verify_endnotes(initial, output, export)})
    checks.append({"footnoteContinuationPages": verify_footnotes(initial, output, export)})
    checks.append({"metadataFields": verify_metadata(initial, output, export)})
    checks.append({"firstChapterAfterFrontMatter": verify_printed_front_matter(initial, output, export)})
    checks.append({"sectionLevelTwoRectoPages": verify_section_breaks(initial, output, export)})
    saved = runtime / "ProfileA" / "Settings" / "Plugins" / "export-pdf.json"
    assert not saved.exists()
    saved.parent.mkdir(parents=True)
    content = json.dumps({"schemaVersion": 1, "values": {
        "PagePreset": "b5", "Landscape": 1, "GutterMm": "3.125", "LineSpacing": "1.5",
    }}).encode()
    saved.write_bytes(content)
    override = output / "printing-override.json"
    override.write_text(json.dumps({"schemaVersion": 1, "converters": {
        "export-pdf": {"PagePreset": "a4"},
    }}), encoding="utf-8")
    for label, args, preset in (
        ("stored", (), "b5"),
        ("profile", ("--profile", override), "a4"),
        ("set", ("--profile", override, "--set", "export-pdf.PagePreset=a6"), "a6"),
    ):
        target = output / f"precedence-{label}.pdf"
        export(target, *args).check_returncode()
        height, width = sizes[preset]
        with pikepdf.open(target, attempt_recovery=False) as doc:
            assert abs(float(doc.pages[0].MediaBox[2]) - width * 72 / 25.4) <= 0.1
            assert abs(float(doc.pages[0].MediaBox[3]) - height * 72 / 25.4) <= 0.1
        assert saved.read_bytes() == content
        checks.append({"settingsSource": label, "widthMm": width, "heightMm": height})
    if runtime_lang:
        shutil.copytree(runtime_lang, cli.parent / "Lang")
        checks.append({"localizedReports": verify_localized_reports(cli, fixture, output / "localized-reports")})
    (output / "observations.json").write_text(json.dumps(checks, indent=2), encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("cli", "fixture", "output"):
        parser.add_argument(f"--{option}", type=Path, required=True)
    parser.add_argument("--runtime-lang", type=Path, help="Generated Lang directory for report localization checks")
    args = parser.parse_args()
    verify(args.cli, args.fixture, args.output, args.runtime_lang)
