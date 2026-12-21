#include "../stdafx.h"
#include "../../common/diagnostics/TraceZone.h"
#include "BodySourceSelectionCoordinator.h"
#include "SourceDocumentTransfer.h"
#include "SourceViewDiagnostics.h"
#include "XmlSelectionPosition.h"
#include "ui/SourceEditorControl.h"
#include "../apputils.h"
#include "../utils/utils.h"
#include "../FBDoc.h"
#include "../view/EditorSelectionState.h"
#include "../StartupTrace.h"

namespace {
using FBEBodySourceTransfer::XmlSelectionPosition;
using HtmlNode = MSHTML::IHTMLDOMNodePtr;
using XmlNode = MSXML2::IXMLDOMNodePtr;

template<class Visitor> bool VisitHtmlChildren(const HtmlNode& parent, const Visitor& visit)
{
 for (HtmlNode child = parent ? parent->firstChild : HtmlNode(); child; child = child->nextSibling) {
  if (child->nodeType != 1) continue;
  if (_wcsicmp(child->nodeName, L"TBODY") == 0) {
   if (!VisitHtmlChildren(child, visit)) return false;
  } else if (!visit(child)) return false;
 }
 return true;
}
template<class Visitor> bool VisitXmlChildren(const XmlNode& parent, const Visitor& visit)
{
 for (XmlNode child = parent ? parent->firstChild : XmlNode(); child; child = child->nextSibling)
  if (child->nodeType == MSXML2::NODE_ELEMENT && !visit(child)) return false;
 return true;
}
int HtmlOrdinal(const HtmlNode& parent, const HtmlNode& target)
{
 int ordinal = 0;
 const bool finished = VisitHtmlChildren(parent, [&](const HtmlNode& child) {
  if (child == target) return false;
  ++ordinal; return true;
 });
 return finished ? -1 : ordinal;
}
int XmlOrdinal(const XmlNode& parent, const XmlNode& target)
{
 int ordinal = 0;
 const bool finished = VisitXmlChildren(parent, [&](const XmlNode& child) {
  if (child == target) return false;
  ++ordinal; return true;
 });
 return finished ? -1 : ordinal;
}
HtmlNode HtmlChild(const HtmlNode& parent, int ordinal)
{
 HtmlNode found;
 VisitHtmlChildren(parent, [&](const HtmlNode& child) {
  if (ordinal-- != 0) return true;
  found = child; return false;
 });
 return found;
}
XmlNode XmlChild(const XmlNode& parent, int ordinal)
{
 XmlNode found;
 VisitXmlChildren(parent, [&](const XmlNode& child) {
  if (ordinal-- != 0) return true;
  found = child; return false;
 });
 return found;
}
CString Name(XmlNode node) { return node ? CString(static_cast<LPCWSTR>(node->baseName)) : CString(); }
HtmlNode HtmlRoot(FB::Doc& document) {
 return MSHTML::IHTMLDocument3Ptr(document.m_body.Document())->getElementById(L"fbw_body");
}
XmlNode ScopeXml(XmlNode root, HtmlNode htmlScope, FB::Doc& document)
{
 const CString kind(static_cast<LPCWSTR>(MSHTML::IHTMLElementPtr(htmlScope)->className));
 if (kind == L"annotation") return root->selectSingleNode(L"*[local-name()='description']/*[local-name()='title-info']/*[local-name()='annotation']");
 if (kind == L"history") return root->selectSingleNode(L"*[local-name()='description']/*[local-name()='document-info']/*[local-name()='history']");
 if (kind != L"body") return XmlNode();
 int ordinal = 0;
 VisitHtmlChildren(HtmlRoot(document), [&](const HtmlNode& child) {
  if (child == htmlScope) return false;
  if (CString(static_cast<LPCWSTR>(MSHTML::IHTMLElementPtr(child)->className)) == L"body") ++ordinal;
  return true;
 });
 XmlNode result;
 VisitXmlChildren(root, [&](const XmlNode& child) {
  if (Name(child) != L"body" || ordinal-- != 0) return true;
  result = child; return false;
 });
 return result;
}
bool Equivalent(HtmlNode html, XmlNode xml)
{
 if (!html || !xml) return false;
 const CString name(Name(xml));
 MSHTML::IHTMLElementPtr element(html);
 CString tag(static_cast<LPCWSTR>(element->tagName)); tag.MakeLower();
 const CString kind(static_cast<LPCWSTR>(element->className));
 if (tag == name) return true;
 if (tag == L"div") return kind == name;
 if (tag == L"p") return name == L"v" || name == L"empty-line" || kind == name || (name == L"date" && kind == L"text-author");
 if (tag == L"em") return name == L"emphasis";
 if (tag == L"strike") return name == L"strikethrough";
 if (tag == L"span") return name == L"style" || (name == L"code" && kind == L"code") || (name == L"image" && kind == L"image");
 return false;
}
XmlNode XmlForHtml(FB::Doc& document, XmlNode root, HtmlNode html)
{
 const HtmlNode body = HtmlRoot(document);
 std::vector<int> path;
 HtmlNode current(html);
 while (current && current->parentNode != body) {
  HtmlNode parent = current->parentNode;
  if (parent && _wcsicmp(parent->nodeName, L"TBODY") == 0) parent = parent->parentNode;
  const int ordinal = HtmlOrdinal(parent, current);
  if (ordinal < 0) return XmlNode();
  path.push_back(ordinal); current = parent;
 }
 if (!current) return XmlNode();
 XmlNode xml = ScopeXml(root, current, document);
 for (auto at = path.rbegin(); xml && at != path.rend(); ++at) xml = XmlChild(xml, *at);
 return Equivalent(html, xml) ? xml : XmlNode();
}
std::vector<int> XmlPath(XmlNode root, XmlNode node)
{
 std::vector<int> path;
 while (node && node != root) {
  const XmlNode parent = node->parentNode;
  const int ordinal = XmlOrdinal(parent, node);
  if (ordinal < 0) return {};
  path.push_back(ordinal); node = parent;
 }
 std::reverse(path.begin(), path.end()); return path;
}
HtmlNode HtmlForXml(FB::Doc& document, XmlNode root, XmlNode node)
{
 XmlNode scope(node);
 while (scope && Name(scope) != L"body" && Name(scope) != L"annotation" && Name(scope) != L"history") scope = scope->parentNode;
 // A section annotation is below a body, so use the outermost mapped scope.
 while (scope && scope->parentNode && scope->parentNode != root && Name(scope->parentNode) != L"title-info" && Name(scope->parentNode) != L"document-info") {
  scope = scope->parentNode;
 }
 if (!scope) return HtmlNode();
 HtmlNode html;
 VisitHtmlChildren(HtmlRoot(document), [&](const HtmlNode& candidate) {
  if (ScopeXml(root, candidate, document) != scope) return true;
  html = candidate; return false;
 });
 const auto path = XmlPath(scope, node);
 for (int child : path) {
  html = HtmlChild(html, child);
  if (!html) return HtmlNode();
 }
 return Equivalent(html, node) ? html : HtmlNode();
}
XmlNode ByPath(XmlNode node, const std::vector<int>& path) {
 for (int child : path) { if (child < 0) return XmlNode(); node = XmlChild(node, child); if (!node) return XmlNode(); }
 return node;
}
void Unavailable(LPCWSTR code) { StartupTrace::Warning(L"selection", code, L"result=0"); }
// Use a real endpoint range: legacy GetSelectionInfo excludes inline descendant
// characters and cannot be used as an offset into an element's complete text.
HtmlNode AfterSubtree(HtmlNode node, HtmlNode root)
{
 while(node && node!=root) { if(node->nextSibling) return node->nextSibling; node=node->parentNode; }
 return HtmlNode();
}
HtmlNode FirstParagraph(HtmlNode node, HtmlNode boundary)
{
 while(node) {
  if(node->nodeType==1 && _wcsicmp(node->nodeName,L"P")==0) return node;
  node=node->firstChild ? node->firstChild : AfterSubtree(node,boundary);
 }
 return HtmlNode();
}
MSHTML::IHTMLElementPtr EndpointElement(FB::Doc& document, XmlNode xmlRoot, MSHTML::IHTMLTxtRangePtr endpoint, bool caret, XmlNode& mapped)
{
 MSHTML::IHTMLElementPtr element(endpoint->parentElement());
 const HtmlNode root=HtmlRoot(document);
 // The owner of a real collapsed caret preserves end/start affinity. Only an
 // unmapped synthetic placeholder needs an equivalent XML-backed boundary.
 if(caret) {
  mapped=XmlForHtml(document,xmlRoot,HtmlNode(element));
  if(mapped) return element;
 }
 // At the beginning of a paragraph MSHTML may report the preceding paragraph
 // as parentElement(). Resolve the actual boundary by comparing native ranges,
 // without searching book text or scanning all preceding paragraphs.
 const auto startsHere = [&](HtmlNode node) {
  if(!node) return false;
  MSHTML::IHTMLTxtRangePtr candidate(endpoint->duplicate());
  candidate->moveToElementText(MSHTML::IHTMLElementPtr(node));
  return candidate->compareEndPoints(L"StartToStart",endpoint)==0;
 };
 if(element && _wcsicmp(element->tagName,L"P")!=0) {
  const HtmlNode first=FirstParagraph(HtmlNode(element)->firstChild,HtmlNode(element));
  if(startsHere(first)) {
   mapped=XmlForHtml(document,xmlRoot,first);
   if(mapped) return MSHTML::IHTMLElementPtr(first);
  }
 }
 for(HtmlNode next=FirstParagraph(AfterSubtree(HtmlNode(element),root),root); next && startsHere(next); next=FirstParagraph(AfterSubtree(next,root),root)) {
  mapped=XmlForHtml(document,xmlRoot,next);
  if(mapped) return MSHTML::IHTMLElementPtr(next);
 }
 return element;
}
bool BodyEndpoint(FB::Doc& document, XmlNode root, const XmlSelectionPosition& positions,
 MSHTML::IHTMLTxtRangePtr range, bool start, int& position)
{
 if (!range) return false;
 MSHTML::IHTMLTxtRangePtr endpoint(range->duplicate());
 // An existing caret already supplies both endpoints; preserve its affinity.
 const bool caret=range->compareEndPoints(L"StartToEnd",range)==0;
 if(!caret) endpoint->collapse(start ? VARIANT_TRUE : VARIANT_FALSE);
 XmlNode xml;
 MSHTML::IHTMLElementPtr element(EndpointElement(document,root,endpoint,caret,xml));
 if (!xml) xml = XmlForHtml(document, root, HtmlNode(element));
 if (!xml) return false;
 MSHTML::IHTMLTxtRangePtr prefix(range->duplicate()); prefix->moveToElementText(element);
 CString text;
 if(prefix->compareEndPoints(L"StartToStart",endpoint)<=0) {
  prefix->setEndPoint(L"EndToStart", endpoint); text=static_cast<LPCWSTR>(prefix->text);
 } else return false;
 const int index = positions.ByPath(XmlPath(root, xml)); if (index < 0) return false;
 position = positions.Position(index, text.GetLength()); return position >= 0;
}
bool PrepareSourceEndpoint(const XmlSelectionPosition& positions, int position,
 SourceBodySelection::Endpoint& endpoint)
{
 int index = positions.AtPosition(position); if (index < 0) return false;
 bool approximate = false;
 for (;;) {
  const auto& element=positions.At(index);
  const std::wstring_view containers[] = {L"body",L"section",L"annotation",L"history",L"title",L"poem",L"stanza",L"epigraph",L"cite",L"table",L"tr"};
  if (std::find(std::begin(containers), std::end(containers), element.name) == std::end(containers) || element.childCount == 0) break;
  index=positions.NearestChild(index, position);approximate=true;
 }
 endpoint.path = positions.Path(index);
 if (!positions.TextOffset(index, position, endpoint.offset, endpoint.exact)) return false;
 endpoint.exact = endpoint.exact && !approximate;
 return true;
}
bool SourceEndpoint(FB::Doc& document, XmlNode root, const SourceBodySelection::Endpoint& position,
 MSHTML::IHTMLTxtRangePtr& endpoint)
{
 const XmlNode xml = ByPath(root, position.path);
 const HtmlNode html = HtmlForXml(document, root, xml); if (!html) return false;
 const int offset = position.offset;
 endpoint = MSHTML::IHTMLBodyElementPtr(document.m_body.Document()->body)->createTextRange();
 endpoint->moveToElementText(MSHTML::IHTMLElementPtr(html)); endpoint->collapse(VARIANT_TRUE);
 if (offset > 0 && endpoint->move(L"character", offset) != offset) return false;
 // Same MSHTML boundary-affinity workaround as CFBEView::GoTo: a collapsed
 // start may otherwise select the end of the preceding element after focus.
 if(offset==0 && MSHTML::IHTMLElementPtr(html)!=endpoint->parentElement() && endpoint->move(L"character",1)==1)
  endpoint->move(L"character",-1);
 return true;
}
}

SourceBodySelection BodySourceSelectionCoordinator::PrepareSourceSelection(const SourceDocumentText& source)
{
 FBE_TRACE_ZONE("Source.PrepareSelectionIndex");
 const XmlSelectionPosition positions(source.TextView());
 SourceBodySelection prepared;
 prepared.caret = source.caret;
 prepared.valid = positions.Valid() && PrepareSourceEndpoint(positions, source.selectionStart, prepared.begin);
 if (prepared.valid) {
  if (source.caret) prepared.end = prepared.begin;
  else prepared.valid = PrepareSourceEndpoint(positions, source.selectionEnd, prepared.end);
 }
 return prepared;
}

void BodySourceSelectionCoordinator::MapSourceSelectionToBody(FB::Doc& document,
 MSXML2::IXMLDOMDocumentPtr xml, const SourceDocumentText& source, EditorSelectionState& selection)
{
 MapSourceSelectionToBody(document, xml, PrepareSourceSelection(source), selection);
}

void BodySourceSelectionCoordinator::MapSourceSelectionToBody(FB::Doc& document,
 MSXML2::IXMLDOMDocumentPtr xml, const SourceBodySelection& source, EditorSelectionState& selection)
{
 FBE_TRACE_ZONE("Source.SelectionToBody");
 selection.BodySource().sourceToBodyTransferred = false;
 selection.BodySource().sourceToBodyApproximate = false;
 MSHTML::IHTMLTxtRangePtr begin, end;
 const XmlNode root = xml ? XmlNode(xml->documentElement) : XmlNode();
 if (!source.valid || !root || !SourceEndpoint(document, root, source.begin, begin) ||
  (!source.caret && !SourceEndpoint(document, root, source.end, end))) { selection.BodyRange() = MSHTML::IHTMLTxtRangePtr(document.m_body.Document()->selection->createRange()); Unavailable(L"BS202"); return; }
 if(!source.caret) begin->setEndPoint(L"EndToStart", end);
 selection.BodyRange() = begin;
 selection.BodySource().sourceToBodyTransferred = true;
 selection.BodySource().sourceToBodyApproximate = !source.begin.exact || !source.end.exact;
 if (selection.BodySource().sourceToBodyApproximate) StartupTrace::Event(L"selection", L"BS203", L"result=1");
}

void BodySourceSelectionCoordinator::MapBodySelectionToSource(FB::Doc& document,
 MSXML2::IXMLDOMDocumentPtr xml, SourceEditorControl& source, const CString& serializedSource,
 EditorSelectionState& selection, FbeSourceDiagnostics::SourceViewPhaseProfiler* profiler)
{
 FBE_TRACE_ZONE("Source.SelectionFromBody");
 selection.BodySource().bodyToSourceTransferred = false;
 const XmlSelectionPosition positions(std::wstring_view(serializedSource, serializedSource.GetLength()));
 int beginPosition = -1, endPosition = -1;
 const auto& range = selection.BodyRange();
 const bool caret = range && range->compareEndPoints(L"StartToEnd", range) == 0;
 if (!xml || !positions.Valid() || !BodyEndpoint(document, xml->documentElement, positions, selection.BodyRange(), true, beginPosition) ||
  (!caret && (!BodyEndpoint(document, xml->documentElement, positions, selection.BodyRange(), false, endPosition) || endPosition < beginPosition))) { Unavailable(L"BS201"); return; }
 if (caret) endPosition = beginPosition;
 if (profiler) profiler->Mark("structural selection mapping", L"SV107");
 const int beginByte = ::WideCharToMultiByte(CP_UTF8, 0, serializedSource, beginPosition, NULL, 0, NULL, NULL);
 const int endByte = endPosition == beginPosition ? beginByte : beginByte + ::WideCharToMultiByte(CP_UTF8, 0, static_cast<LPCWSTR>(serializedSource) + beginPosition, endPosition - beginPosition, NULL, 0, NULL, NULL);
 selection.BodySource().bodyToSourceTransferred = true;
 selection.BodySource().sourceStart = beginByte; selection.BodySource().sourceEnd = endByte;
 source.SendMessage(SCI_SETSELECTIONSTART, beginByte); source.SendMessage(SCI_SETSELECTIONEND, endByte);
 source.SendMessage(SCI_SCROLLCARET);
 if (profiler) profiler->Mark("selection restoration", L"SV108");
}
