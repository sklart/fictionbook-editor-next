"""Создать небольшую серию оригинальных демонстрационных книг FB2 и EPUB."""

import argparse
import base64
from io import BytesIO
from pathlib import Path
from textwrap import dedent
from zipfile import ZIP_DEFLATED, ZipFile

from PIL import Image, ImageDraw


VOLUMES = ("Карта северного берега", "Тропа над заливом",
           "Сад на маяке", "Тихая переправа")


def illustration():
    image = Image.new("RGB", (580, 268), "#e8d9ad")
    draw = ImageDraw.Draw(image)
    draw.ellipse((414, 29, 495, 110), fill="#e1a555")
    draw.polygon([(0, 144), (104, 78), (223, 172), (339, 74),
                  (484, 167), (580, 113), (580, 268), (0, 268)], fill="#71958c")
    draw.polygon([(0, 186), (117, 155), (241, 193), (406, 164),
                  (580, 206), (580, 268), (0, 268)], fill="#2b5b64")
    draw.polygon([(299, 112), (317, 112), (322, 184), (293, 184)], fill="#f3edcf")
    draw.polygon([(292, 113), (308, 93), (324, 113)], fill="#a15139")
    draw.rectangle((304, 119, 313, 130), fill="#e2aa5e")
    for y, start, end in [(215, 72, 179), (229, 340, 465), (248, 164, 275)]:
        draw.line((start, y, end, y), fill="#a8c0ab", width=2)
    stream = BytesIO()
    image.save(stream, format="PNG")
    return base64.b64encode(stream.getvalue()).decode("ascii")


def make_fb2(output):
    cover = illustration()
    for number, title in enumerate(VOLUMES, start=1):
        book = f"""\
        <?xml version="1.0" encoding="UTF-8"?>
        <FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0"
                     xmlns:l="http://www.w3.org/1999/xlink">
          <description>
            <title-info>
              <genre>adv_geo</genre>
              <author><first-name>Лада</first-name><last-name>Ветрова</last-name></author>
              <book-title>{title}</book-title>
              <annotation><p>Полевые записи о береговых маршрутах и старых маяках.</p></annotation>
              <coverpage><image l:href="#shore.png"/></coverpage>
              <lang>ru</lang>
              <sequence name="Путешествия и исследования" number="{number}"/>
            </title-info>
            <document-info>
              <author><nickname>FBE Next</nickname></author>
              <date value="2026-12-27">27 декабря 2026</date>
              <id>9f17a52d-3a3b-4121-ae95-7cfe6c68200{number}</id>
              <version>1.0</version>
            </document-info>
          </description>
          <body>
            <title><p>{title}</p></title>
            <section id="coast">
              <title><p>Часть I. Берег и маяк</p></title>
              <section id="path">
                <title><p>Сигнальный огонь</p></title>
                <p>К рассвету туман рассеялся. Над заливом показалась башня маяка, а на воде проступила светлая полоса отмели.</p>
                <image l:href="#shore.png"/>
                <p>У подножия башни мы нашли старую карту. На ней были отме­чены береговые тропы, наблю­дательная вышка и место для привала<a l:href="#n1" type="note">[1]</a>.</p>
              </section>
              <section id="journal">
                <title><p>Полевой журнал</p></title>
                <p>Запись о маршруте</p>
                <p>Четыре наблюдательных пункта соединяет старая тропа над водой.</p>
                <table>
                  <tr><th colspan="2">Пункты наблюдения</th><th>Отметка</th></tr>
                  <tr><td rowspan="2">Северный берег</td><td>Маяк</td><td>Утро</td></tr>
                  <tr><td>Переправа</td><td>Полдень</td></tr>
                </table>
              </section>
            </section>
            <section id="bay">
              <title><p>Часть II. За мысом</p></title>
              <section id="crossing">
                <title><p>Переправа</p></title>
                <p>Запись о маршруте</p>
                <p>Лодку привязали к старой пристани и отправились к дому смотрителя.</p>
              </section>
            </section>
          </body>
          <body name="notes">
            <title><p>Примечания</p></title>
            <section id="n1"><title><p>1</p></title><p>На карте это место обозначено тремя точками.</p></section>
          </body>
          <binary id="shore.png" content-type="image/png">{cover}</binary>
        </FictionBook>
        """
        (output / f"Tom-{number:02}.fb2").write_text(dedent(book), encoding="utf-8")


def make_epub(output):
    with ZipFile(output / "Putevoy-zhurnal.epub", "w", ZIP_DEFLATED) as book:
        book.writestr("mimetype", "application/epub+zip", compress_type=0)
        book.writestr("META-INF/container.xml", """<container version="1.0"
 xmlns="urn:oasis:names:tc:opendocument:xmlns:container"><rootfiles>
 <rootfile full-path="package.opf" media-type="application/oebps-package+xml"/>
 </rootfiles></container>""")
        book.writestr("package.opf", """<package xmlns="http://www.idpf.org/2007/opf"
 version="3.0" unique-identifier="id"><metadata xmlns:dc="http://purl.org/dc/elements/1.1/">
 <dc:identifier id="id">urn:uuid:9f17a52d-3a3b-4121-ae95-7cfe6c682005</dc:identifier>
 <dc:title>Путевой журнал</dc:title><dc:language>ru</dc:language>
 <dc:creator>Лада Ветрова</dc:creator><meta property="dcterms:modified">2026-12-27T00:00:00Z</meta>
 </metadata><manifest><item id="nav" href="nav.xhtml" properties="nav"
 media-type="application/xhtml+xml"/><item id="chapter" href="chapter.xhtml"
 media-type="application/xhtml+xml"/></manifest><spine><itemref idref="chapter"/></spine></package>""")
        book.writestr("nav.xhtml", """<html xmlns="http://www.w3.org/1999/xhtml"
 xmlns:epub="http://www.idpf.org/2007/ops" xml:lang="ru"><head><title>Оглавление</title></head>
 <body><nav epub:type="toc"><ol><li><a href="chapter.xhtml">У пристани</a></li></ol></nav></body></html>""")
        book.writestr("chapter.xhtml", """<html xmlns="http://www.w3.org/1999/xhtml" xml:lang="ru">
 <head><title>У пристани</title></head><body><h1>У пристани</h1>
 <p>На рассвете мы продолжили путь вдоль берега.</p></body></html>""")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    make_fb2(args.output)
    make_epub(args.output)
