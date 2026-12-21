#include "stdafx.h"
#include "VisualDomNormalizer.h"
#include "../StartupTrace.h"
#include "../apputils.h"
#include "../utils/utils.h"
#include <algorithm>
#include <new>
#include <vector>

namespace FbeVisualDom {
HRESULT RestoreBodySpaces(IDispatch* root, wchar_t placeholder, bool followingSiblings) noexcept
{
	if (placeholder < 0xE000 || placeholder > 0xF8FF) return E_INVALIDARG;

	try
	{
		MSHTML::IHTMLDOMNodePtr node(root);
		if (!node) return E_NOINTERFACE;
		// Retain only the continuation at each ancestor. Wide books can have
		// hundreds of thousands of siblings in one structural container.
		std::vector<MSHTML::IHTMLDOMNodePtr> pending;
		const bool trace = StartupTrace::Enabled();
		LARGE_INTEGER frequency{}, started{}, checkpoint{};
		LONGLONG readTicks = 0, replaceTicks = 0, writeTicks = 0;
		ULONGLONG visited = 0, reads = 0, writes = 0;
		if (trace) {
			::QueryPerformanceFrequency(&frequency);
			::QueryPerformanceCounter(&started);
		}
		const auto beginPhase = [&]() {
			if (trace) ::QueryPerformanceCounter(&checkpoint);
		};
		const auto endPhase = [&](LONGLONG& ticks) {
			if (trace) {
				LARGE_INTEGER now;
				::QueryPerformanceCounter(&now);
				ticks += now.QuadPart - checkpoint.QuadPart;
			}
		};
		bool isRoot = !followingSiblings;
		while (node)
		{
			if (trace) ++visited;
			MSHTML::IHTMLDOMNodePtr next;
			if (!isRoot) next = node->nextSibling;
			isRoot = false;
			if (node->nodeType == 3)
			{
				CComVariant value;
				beginPhase();
				CheckError(node->get_nodeValue(&value));
				endPhase(readTicks);
				if (trace) ++reads;
				if (value.vt == VT_BSTR && value.bstrVal) {
					beginPhase();
					wchar_t* const end = value.bstrVal + ::SysStringLen(value.bstrVal);
					wchar_t* first = std::find(value.bstrVal, end, placeholder);
					if (first != end) {
						std::replace(first, end, placeholder, L' ');
						endPhase(replaceTicks);
						beginPhase();
						CheckError(node->put_nodeValue(value));
						endPhase(writeTicks);
						if (trace) ++writes;
					} else endPhase(replaceTicks);
				}
			}
			else if (MSHTML::IHTMLDOMNodePtr child(node->firstChild); child)
			{
				if (next) pending.push_back(std::move(next));
				node = std::move(child);
				continue;
			}
			node = std::move(next);
			if (!node && !pending.empty()) {
				node = std::move(pending.back());
				pending.pop_back();
			}
		}
		if (trace && frequency.QuadPart > 0) {
			LARGE_INTEGER finished;
			::QueryPerformanceCounter(&finished);
			const auto milliseconds = [&](LONGLONG ticks) {
				return static_cast<ULONGLONG>(ticks * 1000 / frequency.QuadPart);
			};
			const LONGLONG total = finished.QuadPart - started.QuadPart;
			CString details;
			details.Format(L"count=%llu; duration-ms=%llu", visited, milliseconds(total - readTicks - replaceTicks - writeTicks));
			StartupTrace::Event(L"whitespace", L"WS100", details);
			details.Format(L"count=%llu; duration-ms=%llu", reads, milliseconds(readTicks));
			StartupTrace::Event(L"whitespace", L"WS101", details);
			details.Format(L"duration-ms=%llu", milliseconds(replaceTicks));
			StartupTrace::Event(L"whitespace", L"WS102", details);
			details.Format(L"count=%llu; duration-ms=%llu", writes, milliseconds(writeTicks));
			StartupTrace::Event(L"whitespace", L"WS103", details);
		}
		return S_OK;
	}
	catch (const _com_error& error) { return error.Error(); }
	catch (const std::bad_alloc&) { return E_OUTOFMEMORY; }
	catch (const CAtlException& error) { return error.m_hr; }
}

static bool IsNativeTableBlockName(const _bstr_t &name) {
  return U::scmp(name, L"TABLE") == 0;
}
static bool IsComment(MSHTML::IHTMLDOMNode* node) {
  return node->nodeType == 8 || U::scmp(node->nodeName, L"!") == 0;
}
static bool HasDivClass(MSHTML::IHTMLDOMNode *node, const wchar_t *className) {
  MSHTML::IHTMLElementPtr element(node);
  return element && U::scmp(element->tagName, L"DIV") == 0 &&
         U::scmp(element->className, className) == 0;
}
static bool SectionBodyBlock(MSHTML::IHTMLDOMNodePtr node) {
  return U::scmp(node->nodeName, L"P") == 0 || IsNativeTableBlockName(node->nodeName) ||
         HasDivClass(node, L"cite") || HasDivClass(node, L"poem");
}
static bool HasSectionBody(MSHTML::IHTMLDOMNodePtr section) {
  for (MSHTML::IHTMLDOMNodePtr child(section->firstChild); child; child = child->nextSibling)
    if (SectionBodyBlock(child)) return true;
  return false;
}
static bool IsFlatSectionContent(MSHTML::IHTMLDOMNodePtr section) {
  for (MSHTML::IHTMLDOMNodePtr child(section->firstChild); child; child = child->nextSibling)
    if (!SectionBodyBlock(child) && !HasDivClass(child, L"image") && !IsComment(child)) return false;
  return true;
}
static bool ContainsOnlyVerses(MSHTML::IHTMLDOMNodePtr stanza) {
  for (MSHTML::IHTMLDOMNodePtr child(stanza->firstChild); child; child = child->nextSibling)
    if (U::scmp(child->nodeName, L"P") != 0 || _bstr_t(MSHTML::IHTMLElementPtr(child)->className).length())
      return false;
  return true;
}
static bool ContainsMultipleStanzas(MSHTML::IHTMLDOMNodePtr poem) {
  unsigned count = 0;
  for (MSHTML::IHTMLDOMNodePtr child(poem->firstChild); child; child = child->nextSibling) {
    if (!HasDivClass(child, L"stanza") || !ContainsOnlyVerses(child) || !child->firstChild)
      return false;
    ++count;
  }
  return count > 1;
}
MSHTML::IHTMLDOMNodePtr ExpandStructuralPasteScope(MSHTML::IHTMLDOMNodePtr root) {
  if (!HasDivClass(root, L"stanza")) return root;
  MSHTML::IHTMLDOMNodePtr poem(root->parentNode);
  if (!HasDivClass(poem, L"poem")) return root;
  for (MSHTML::IHTMLDOMNodePtr child(root->firstChild); child; child = child->nextSibling)
    if (HasDivClass(child, L"poem") && ContainsMultipleStanzas(child)) return poem;
  return root;
}
static void InsertBeforeOrAppend(MSHTML::IHTMLDOMNodePtr parent, MSHTML::IHTMLDOMNodePtr node,
                                 MSHTML::IHTMLDOMNodePtr successor) {
  if (successor) parent->insertBefore(node, successor.GetInterfacePtr());
  else parent->appendChild(node);
}
static _bstr_t EffectiveLanguage(MSHTML::IHTMLElementPtr element) {
  for (; element; element = element->parentElement) {
    const _bstr_t language(AU::GetAttrB(element, L"xml:lang"));
    if (language.length()) return language;
  }
  return {};
}
static void PreserveInheritedLanguage(MSHTML::IHTMLDOMNodePtr node, const _bstr_t& language) {
  if (node->nodeType != 1) return;
  MSHTML::IHTMLElementPtr element(node);
  if (!element || AU::GetAttrB(element, L"xml:lang").length()) return;

  const _bstr_t tag(element->tagName), kind(element->className);
  if (U::scmp(tag, L"P") == 0 || U::scmp(tag, L"TD") == 0 || U::scmp(tag, L"TH") == 0 ||
      (U::scmp(tag, L"DIV") == 0 &&
        (U::scmp(kind, L"cite") == 0 || U::scmp(kind, L"poem") == 0 || U::scmp(kind, L"stanza") == 0 ||
         U::scmp(kind, L"section") == 0 || U::scmp(kind, L"title") == 0 || U::scmp(kind, L"annotation") == 0 ||
         U::scmp(kind, L"history") == 0 || U::scmp(kind, L"td") == 0 || U::scmp(kind, L"th") == 0))) {
    element->setAttribute(L"xml:lang", _variant_t(language), 0);
    return;
  }
  // Tables, rows and epigraphs have no language attribute in the FB2 schema.
  for (MSHTML::IHTMLDOMNodePtr child(node->firstChild); child; child = child->nextSibling)
    PreserveInheritedLanguage(child, language);
}
static void PromoteStanzas(MSHTML::IHTMLDocument2Ptr document, MSHTML::IHTMLDOMNodePtr receiver,
                           MSHTML::IHTMLDOMNodePtr wrapper) {
  MSHTML::IHTMLDOMNodePtr poem(receiver->parentNode);
  const bool hasPrefix = !!wrapper->previousSibling;
  MSHTML::IHTMLDOMNodePtr successor = hasPrefix ? MSHTML::IHTMLDOMNodePtr(receiver->nextSibling) : receiver;
  if (hasPrefix && wrapper->nextSibling) {
    MSHTML::IHTMLDOMNodePtr tail(receiver->cloneNode(VARIANT_FALSE));
    MSHTML::IHTMLElementPtr(tail)->removeAttribute(L"id", 0);
    while (MSHTML::IHTMLDOMNodePtr child = wrapper->nextSibling) tail->appendChild(child);
    InsertBeforeOrAppend(poem, tail, successor);
    successor = tail;
  }
  MSHTML::IHTMLElementPtr wrapperElement(wrapper);
  const _bstr_t id(wrapperElement->id), language(EffectiveLanguage(wrapperElement));
  const bool preserveLanguage = language.length() && language != EffectiveLanguage(MSHTML::IHTMLElementPtr(poem));
  if (id.length()) {
    MSHTML::IHTMLElementPtr anchor(document->createElement(L"P"));
    anchor->id = id;
    MSHTML::IHTMLDOMNodePtr firstStanza(wrapper->firstChild);
    firstStanza->insertBefore(MSHTML::IHTMLDOMNodePtr(anchor), MSHTML::IHTMLDOMNodePtr(firstStanza->firstChild).GetInterfacePtr());
  }
  while (MSHTML::IHTMLDOMNodePtr child = wrapper->firstChild) {
    if (preserveLanguage) PreserveInheritedLanguage(child, language);
    InsertBeforeOrAppend(poem, child, successor);
  }
  wrapper->removeNode(VARIANT_TRUE);
  // Keep the receiver until its parent has finished iterating over it.
}
static void UnwrapContainer(MSHTML::IHTMLDocument2Ptr document, MSHTML::IHTMLDOMNodePtr parent,
                            MSHTML::IHTMLDOMNodePtr wrapper) {
  const MSHTML::IHTMLElementPtr element(wrapper);
  const _bstr_t id(element->id), language(AU::GetAttrB(element, L"xml:lang"));
  const bool preserveLanguage = language.length() && language != EffectiveLanguage(MSHTML::IHTMLElementPtr(parent));
  if (id.length()) {
    // Keep an anchor even when both the receiver and its pasted paragraphs already have IDs.
    MSHTML::IHTMLElementPtr anchor(document->createElement(L"P"));
    anchor->id = id;
    parent->insertBefore(MSHTML::IHTMLDOMNodePtr(anchor), wrapper.GetInterfacePtr());
  }
  while (MSHTML::IHTMLDOMNodePtr child = wrapper->firstChild) {
    if (preserveLanguage) PreserveInheritedLanguage(child, language);
    parent->insertBefore(child, wrapper.GetInterfacePtr());
  }
  wrapper->removeNode(VARIANT_TRUE);
}
// Copying a whole block can preserve the copied DIV inside its receiver.
// Remove only illegal wrappers, retaining their children in the original order.
static void FlattenNestedContainers(MSHTML::IHTMLDocument2Ptr document, MSHTML::IHTMLDOMNodePtr node) {
  if (!node || node->nodeType != 1)
    return;
  const _bstr_t kind = U::scmp(node->nodeName, L"DIV") == 0 ?
      MSHTML::IHTMLElementPtr(node)->className : _bstr_t();
  const auto isKind = [&](LPCWSTR name) { return U::scmp(kind, name) == 0; };
  const bool stanza = isKind(L"stanza");
  const bool flatContainer = isKind(L"title") || isKind(L"epigraph") || isKind(L"cite") ||
      isKind(L"annotation") || isKind(L"history") || stanza;
  const bool mixedSection = isKind(L"section") && HasSectionBody(node);
  for (MSHTML::IHTMLDOMNodePtr current(node->firstChild); current;) {
    MSHTML::IHTMLDOMNodePtr next = current->nextSibling;
    FlattenNestedContainers(document, current);
    if ((flatContainer && HasDivClass(current, kind)) ||
        (mixedSection && HasDivClass(current, L"section") && IsFlatSectionContent(current))) {
      UnwrapContainer(document, node, current);
    } else if (stanza && HasDivClass(current, L"poem")) {
      // MSHTML places a complete one-stanza poem inside the destination stanza
      // when the caret is in a verse. Recover the verses at the insertion point.
      MSHTML::IHTMLDOMNodePtr copiedStanza(current->firstChild);
      if (HasDivClass(node->parentNode, L"poem") && ContainsMultipleStanzas(current)) {
        PromoteStanzas(document, node, current);
        if (next && next->parentNode != node) next = nullptr;
      } else if (HasDivClass(copiedStanza, L"stanza") && !copiedStanza->nextSibling &&
          ContainsOnlyVerses(copiedStanza)) {
        UnwrapContainer(document, current, copiedStanza);
        UnwrapContainer(document, node, current);
      }
    }
    current = next;
  }
}
static MSHTML::IHTMLDOMNodePtr FindContainingSection(MSHTML::IHTMLDOMNodePtr node) {
  for (MSHTML::IHTMLDOMNodePtr current(node); current; current = current->parentNode)
    if (HasDivClass(current, L"section"))
      return current;
  return MSHTML::IHTMLDOMNodePtr();
}
// A paste at a title boundary can also make MSHTML produce two direct title
// children.  Keep the first title and append every later title's nodes, so the
// author-visible text and inline formatting remain intact.
static void MergeDirectSectionTitles(MSHTML::IHTMLDOMNodePtr section) {
  if (!HasDivClass(section, L"section"))
    return;
  MSHTML::IHTMLDOMNodePtr firstTitle;
  for (MSHTML::IHTMLDOMNodePtr current(section->firstChild); current;) {
    MSHTML::IHTMLDOMNodePtr next = current->nextSibling;
    if (HasDivClass(current, L"title")) {
      if (!firstTitle)
        firstTitle = current;
      else {
        const _bstr_t language(EffectiveLanguage(MSHTML::IHTMLElementPtr(current)));
        const bool preserveLanguage = language.length() && language != EffectiveLanguage(MSHTML::IHTMLElementPtr(firstTitle));
        while (MSHTML::IHTMLDOMNodePtr child = current->firstChild) {
          if (preserveLanguage) PreserveInheritedLanguage(child, language);
          firstTitle->appendChild(child);
        }
        current->removeNode(VARIANT_TRUE);
      }
    }
    current = next;
  }
}
static bool IsEmptyElement(MSHTML::IHTMLDOMNode *node, const _bstr_t& name) {
  if (U::scmp(name, L"!") == 0)
    return false;
  // BR is converted to a paragraph boundary later in normalization; an empty
  // P is an author-visible empty line.  Neither is disposable whitespace.
  if (U::scmp(name, L"P") == 0 || U::scmp(name, L"BR") == 0)
    return false;
  if (U::scmp(name, L"DIV") == 0 &&
      U::scmp(MSHTML::IHTMLElementPtr(node)->className, L"image") == 0)
    return false;
  if (U::scmp(name, L"IMG") == 0)
    return false;
  if (node->hasChildNodes() == VARIANT_FALSE)
    return true;
  if (U::scmp(name, L"A") == 0 || (bool)node->firstChild->nextSibling ||
      node->firstChild->nodeType != 3)
    return false;
  // Whitespace inside an inline element is text, not an empty node: it can
  // separate words across formatting boundaries and must survive saving.
  for (MSHTML::IHTMLDOMNodePtr parent(node->parentNode); parent; parent = parent->parentNode) {
    const _bstr_t parentName(parent->nodeName);
    if (U::scmp(parentName, L"P") == 0 || U::scmp(parentName, L"TD") == 0 || U::scmp(parentName, L"TH") == 0)
      return false;
    if (U::scmp(parentName, L"DIV") == 0) break;
  }
  return U::is_whitespace(node->firstChild->nodeValue.bstrVal);
}
static bool RemoveEmptyElementChildren(MSHTML::IHTMLDOMNode *node, const _bstr_t& name) {
  if (U::scmp(name, L"TABLE") == 0 || U::scmp(name, L"TBODY") == 0 ||
      U::scmp(name, L"TR") == 0 || U::scmp(name, L"TD") == 0 ||
      U::scmp(name, L"TH") == 0)
    return false;
  bool removed = false;
  for (MSHTML::IHTMLDOMNodePtr current(node->firstChild); current;) {
    MSHTML::IHTMLDOMNodePtr next;
    try {
      next = current->nextSibling;
    } catch (...) {
      return true; // Keep the follow-up pass after an incomplete scan.
    }
    if (current->nodeType == 1) {
      const _bstr_t childName(current->nodeName);
      removed |= RemoveEmptyElementChildren(current, childName);
      if (IsEmptyElement(current, childName)) {
        current->removeNode(VARIANT_TRUE);
        removed = true;
      }
    }
    current = next;
  }
  return removed;
}
static bool RemoveEmptyNodes(MSHTML::IHTMLDOMNode *node) {
  return node && node->nodeType == 1 && RemoveEmptyElementChildren(node, _bstr_t(node->nodeName));
}
static void MoveUp(bool copyFormatting, MSHTML::IHTMLDOMNodePtr &node) {
  MSHTML::IHTMLDOMNodePtr parent(node->parentNode);
  MSHTML::IHTMLElement2Ptr element(parent);
  if (copyFormatting) {
    MSHTML::IHTMLDOMNodePtr clone(parent->cloneNode(VARIANT_FALSE));
    while ((bool)node->firstChild)
      clone->appendChild(node->firstChild);
    node->appendChild(clone);
  }
  if ((bool)node->nextSibling) {
    MSHTML::IHTMLDOMNodePtr clone(parent->cloneNode(VARIANT_FALSE));
    while ((bool)node->nextSibling)
      clone->appendChild(node->nextSibling);
    element->insertAdjacentElement(L"afterEnd", MSHTML::IHTMLElementPtr(clone));
    if (U::scmp(parent->nodeName, L"P") == 0)
      MSHTML::IHTMLElement3Ptr(clone)->inflateBlock = VARIANT_TRUE;
  }
  node->removeNode(VARIANT_TRUE);
  node = element->insertAdjacentElement(L"afterEnd",
                                        MSHTML::IHTMLElementPtr(node));
}
bool BubbleUp(MSHTML::IHTMLDOMNode *node, const wchar_t *name) {
  MSHTML::IHTMLElement2Ptr element(node);
  MSHTML::IHTMLElementCollectionPtr elements(
      element->getElementsByTagName(name));
  const long length = elements->length;
  for (long index = 0; index < length; ++index) {
    MSHTML::IHTMLDOMNodePtr child(elements->item(index));
    if (!child)
      break;
    for (int level = 0; child->parentNode != node && level < 30; ++level)
      MoveUp(true, child);
    MoveUp(false, child);
  }
  return length != 0;
}
bool IsDirectSectionImage(MSHTML::IHTMLDOMNode *node) {
  MSHTML::IHTMLElementPtr image(node), parent(image ? image->parentElement : MSHTML::IHTMLElementPtr());
  return image && parent && U::scmp(image->tagName, L"DIV") == 0 && U::scmp(image->className, L"image") == 0 && U::scmp(parent->tagName, L"DIV") == 0 && U::scmp(parent->className, L"section") == 0;
}
bool RelocateParagraphs(MSHTML::IHTMLDOMNode *node) {
  if (!node || node->nodeType != 1)
    return false;
  _bstr_t name(node->nodeName);
  if (U::scmp(name, L"TABLE") == 0 || U::scmp(name, L"TBODY") == 0 ||
      U::scmp(name, L"TR") == 0 || U::scmp(name, L"TD") == 0 ||
      U::scmp(name, L"TH") == 0)
    return false;
  bool moved = false;
  for (MSHTML::IHTMLDOMNodePtr current(node->firstChild); current;
       current = current->nextSibling)
    if (current->nodeType == 1) {
      if (!U::scmp(current->nodeName, L"P")) {
        moved |= BubbleUp(current, L"P");
        moved |= BubbleUp(current, L"DIV");
      } else
        moved |= RelocateParagraphs(current);
    }
  return moved;
}
bool PackText(MSHTML::IHTMLElement2Ptr element,
              MSHTML::IHTMLDocument2 *document) {
  MSHTML::IHTMLElementCollectionPtr elements(
      element->getElementsByTagName(L"DIV"));
  const long length = elements->length;
  bool packed = false;
  for (long index = 0; index < length; ++index) {
    MSHTML::IHTMLDOMNodePtr div(elements->item(index));
    if (U::scmp(MSHTML::IHTMLElementPtr(div)->className, L"image") == 0)
      continue;
    for (MSHTML::IHTMLDOMNodePtr current(div->firstChild); current;) {
      _bstr_t name(current->nodeName);
      if (U::scmp(name, L"P") && U::scmp(name, L"DIV") &&
          !IsNativeTableBlockName(name) && !IsComment(current)) {
        MSHTML::IHTMLElementPtr paragraph(document->createElement(L"P"));
        MSHTML::IHTMLDOMNodePtr paragraphNode(paragraph);
        current->replaceNode(paragraphNode);
        packed = true;
        paragraphNode->appendChild(current);
        while ((bool)paragraphNode->nextSibling) {
          name = paragraphNode->nextSibling->nodeName;
          if (U::scmp(name, L"P") == 0 || U::scmp(name, L"DIV") == 0 ||
              IsNativeTableBlockName(name) || IsComment(paragraphNode->nextSibling))
            break;
          paragraphNode->appendChild(paragraphNode->nextSibling);
        }
        current = paragraphNode->nextSibling;
      } else
        current = current->nextSibling;
    }
  }
  return packed;
}
static bool SplitBRs(MSHTML::IHTMLElement2Ptr element) {
  // Replacing an entire structural owner reparses unaffected paragraphs and
  // turns MSHTML's serialized inter-paragraph whitespace into new range steps.
  // Rewrite only paragraphs that actually contain a BR, retaining their owner
  // and all unaffected sibling nodes (and their live selection coordinates).
  MSHTML::IHTMLElementCollectionPtr breaks(element->getElementsByTagName(L"BR"));
  if (breaks && breaks->length == 0) return false;
  MSHTML::IHTMLElementCollectionPtr collection(element->getElementsByTagName(L"P"));
  std::vector<MSHTML::IHTMLElementPtr> paragraphs;
  const long paragraphCount = collection ? collection->length : 0;
  for (long i = 0; i < paragraphCount; ++i) paragraphs.push_back(MSHTML::IHTMLElementPtr(collection->item(i)));
  MSHTML::IHTMLElementPtr root(element);
  if (root && U::scmp(root->tagName, L"P") == 0) paragraphs.push_back(root);
  bool split = false;
  for (const auto& paragraph : paragraphs) {
    CString html(static_cast<LPCWSTR>(paragraph->outerHTML));
    if (html.Replace(L"<BR>", L"</P><P>") > 0) {
      paragraph->outerHTML = html.AllocSysString();
      split = true;
    }
  }
  return split;
}
void NormalizeStructure(MSHTML::IHTMLDocument2Ptr document,
                        MSHTML::IHTMLDOMNodePtr root, bool tracePhases) {
  const auto phase = [tracePhases](const wchar_t* code, const wchar_t* name) {
    if (tracePhases) StartupTrace::Event(L"normalization", code, name);
  };
  phase(L"N130", L"operation=normalize nested structural containers");
	FlattenNestedContainers(document, root);
	// A title is itself a valid normalization scope.  Still repair the one
	// enclosing section when needed, rather than escalating a title paste to
	// a BODY-wide pass.
	MergeDirectSectionTitles(FindContainingSection(root));
  phase(L"N131", L"operation=relocate nested paragraphs");
  const bool relocated = RelocateParagraphs(root);
  phase(L"N132", L"operation=remove empty elements");
  const bool removed = RemoveEmptyNodes(root);
  phase(L"N133", L"operation=wrap structural text");
  const bool packed = PackText(MSHTML::IHTMLElement2Ptr(root), document);
  // Removing empty nodes cannot introduce a nested block. Repeat the scan
  // only when an earlier pass moved a block or created a new paragraph.
  phase(L"N134", L"operation=relocate paragraphs after structural changes");
  if (relocated || packed) RelocateParagraphs(root);
  phase(L"N135", L"operation=split paragraphs at line breaks");
  const bool split = SplitBRs(MSHTML::IHTMLElement2Ptr(root));
  phase(L"N136", L"operation=remove empty elements after structural changes");
  if (removed || relocated || packed || split) RemoveEmptyNodes(root);
  phase(L"N137", L"operation=normalize structure completed");
}
void KillDivs(MSHTML::IHTMLElement2Ptr element) {
  MSHTML::IHTMLElementCollectionPtr divs(element->getElementsByTagName(L"DIV"));
  while (divs->length > 0)
    MSHTML::IHTMLDOMNodePtr(divs->item(0L))->removeNode(VARIANT_FALSE);
}
void KillStyles(MSHTML::IHTMLElement2Ptr element) {
  MSHTML::IHTMLElementCollectionPtr paragraphs(
      element->getElementsByTagName(L"P"));
  for (long index = 0; index < paragraphs->length; ++index)
    CheckError(
        MSHTML::IHTMLElementPtr(paragraphs->item(index))->put_className(NULL));
}
const wchar_t* LocalLinkFragment(const _variant_t& href) {
  if (href.vt != VT_BSTR || !href.bstrVal ||
      ::SysStringLen(href.bstrVal) <= 11 || wcsncmp(href.bstrVal, L"file://", 7) != 0)
    return nullptr;
  return wcschr(href.bstrVal, L'#');
}
void FixupParagraphs(MSHTML::IHTMLElement2Ptr element) {
  MSHTML::IHTMLElementCollectionPtr paragraphs(
      element->getElementsByTagName(L"P"));
  const long count = paragraphs->length;
  for (long index = 0; index < count; ++index) {
    MSHTML::IHTMLElement3Ptr paragraph(paragraphs->item(index));
    VARIANT_BOOL inflated = VARIANT_FALSE;
    if (FAILED(paragraph->get_inflateBlock(&inflated)) || inflated != VARIANT_TRUE)
      paragraph->inflateBlock = VARIANT_TRUE;
  }
}
} // namespace FbeVisualDom
