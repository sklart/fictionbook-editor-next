#include "../../src/export-pdf/PrintDocument.h"

#include <atlbase.h>
#include <cassert>
#include <string_view>

namespace {

using namespace FbePrint;

DocumentResult Parse(std::string_view xml, const DocumentLimits& limits = {16384, 1000},
    const std::function<bool()>& cancelled = {})
{
    ATL::CComPtr<IStream> stream;
    assert(SUCCEEDED(::CreateStreamOnHGlobal(nullptr, TRUE, &stream)));
    assert(SUCCEEDED(stream->Write(xml.data(), static_cast<ULONG>(xml.size()), nullptr)));
    const auto result = ReadPrintDocument(stream, limits, cancelled);
    ULARGE_INTEGER offset{};
    assert(SUCCEEDED(stream->Seek({}, STREAM_SEEK_CUR, &offset)) && offset.QuadPart == xml.size());
    return result;
}

}

int main()
{
    assert(SUCCEEDED(::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
    constexpr std::string_view book = u8R"(
<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0"
             xmlns:ref="http://www.w3.org/1999/xlink">
 <description><title-info><book-title>Название</book-title></title-info></description>
 <body>
  <section id="main">
   <title><p>Заголовок</p></title>
   <p>Текст <strong>жирный</strong> <a type="note" ref:href="#n">[1]</a>.</p>
   <table><tr><th colspan="2">Данные</th></tr></table>
   <image ref:href="#picture"/>
   <poem><stanza><v>Строка</v></stanza><date value="1850-01-01">1850</date></poem>
  </section>
 </body>
 <body name="notes"><section id="n"><p>Примечание</p></section></body>
 <binary id="picture" content-type="image/png">YWJj</binary>
</FictionBook>)";
    const auto result = Parse(book);
    assert(result.status == DocumentStatus::Ok && result.book);
    const auto& content = result.book->children;
    assert(content.size() == 4 && content.front().kind == PrintNodeKind::Description);
    assert(content.front().children.front().children.front().children.front().text == L"Название");
    const auto& section = content[1].children.front();
    assert(section.kind == PrintNodeKind::Section && section.attributes.front().value == L"main");
    const auto& contentParagraph = section.children[1];
    assert(contentParagraph.children.size() == 5);
    assert(contentParagraph.children[0].text == L"Текст ");
    assert(contentParagraph.children[1].kind == PrintNodeKind::Strong);
    assert(contentParagraph.children[2].text == L" ");
    const auto& noteLink = contentParagraph.children[3];
    assert(noteLink.kind == PrintNodeKind::Link);
    assert(noteLink.attributes[1].nameSpace == L"http://www.w3.org/1999/xlink");
    assert(noteLink.attributes[1].value == L"#n");
    const auto& cell = section.children[2].children.front().children.front();
    assert(cell.kind == PrintNodeKind::HeaderCell && cell.attributes.front().value == L"2");
    assert(section.children[3].kind == PrintNodeKind::Image);
    assert(section.children[4].children[1].kind == PrintNodeKind::Date);
    assert(content[2].attributes.front().value == L"notes");
    assert(content[3].kind == PrintNodeKind::Binary && content[3].children.front().text == L"YWJj");

    const auto dtd = Parse(R"(<!DOCTYPE FictionBook [<!ENTITY test "unused">]>
<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0"/>)");
    assert(dtd.status == DocumentStatus::InvalidXml && !dtd.book);
    assert(Parse("<FictionBook/>").status == DocumentStatus::UnsupportedElement);
    assert(Parse(R"(<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0"/>)").status ==
        DocumentStatus::InvalidXml);
    assert(Parse("<FictionBook>").status == DocumentStatus::InvalidXml);
    assert(Parse(book, {1, 1000}).status == DocumentStatus::SizeLimit);
    assert(Parse(book, {16384, 2}).status == DocumentStatus::SizeLimit);
    assert(Parse(book, {16384, 1000}, [] { return true; }).status == DocumentStatus::Cancelled);
    ::CoUninitialize();
}
