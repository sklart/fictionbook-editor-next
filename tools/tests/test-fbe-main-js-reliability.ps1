$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path $PSScriptRoot)
$source = Get-Content -Raw -LiteralPath (Join-Path $root 'runtime\main.js')

if($source -match 'hasChildNodes(?!\()') { throw 'hasChildNodes must always be invoked.' }
foreach($required in @(
    'if (!list[0] || !list[0].value) return;',
    'var prevImageShowTimer = null;',
    'window.clearTimeout(prevImageShowTimer);',
    'window.setTimeout(function()',
    'for(var i=divs.length-1; i >= 0; i--)',
    'if(r.parentElement()!==elem',
    'return rng.parentElement();',
    'var re0=new RegExp("&","g");',
    'ImagesInfo.length=0;',
    'function UpdateBinaryReferences(oldId, newId)',
    'function BinaryIsReferenced(id)',
    'function LocalizedBinaryMessage(key)',
    'fbe.binary.id.empty',
    'fbe.binary.id.invalid',
    'fbe.binary.id.duplicate',
    'fbe.binary.delete.referenced'
)) {
    if(-not $source.Contains($required)) { throw "Missing main.js reliability fix: $required" }
}
foreach($hardcoded in @('Binary ID must not be empty.', 'A binary with this ID already exists.', 'This binary is still used by the book or its cover and cannot be deleted.')) {
    if($source.Contains($hardcoded)) { throw "Binary editor message must be localized, not hardcoded: $hardcoded" }
}
if($source -notmatch 'else\s+ShowPrevImage\("fbw-internal:"\+list\[0\]\.value\);') { throw 'ShowCoverImage must use preview mode only when requested.' }
if($source -match 'setTimeout\s*\(\s*[\x27\x22]') { throw 'Image preview must not use a string timer.' }
if($source -match 'for\(var i=0; i < divs\.length; i\+\+\)') { throw 'apiCleanUp must iterate a live collection backwards.' }
if($source -match 'imgs\[i\]\.src=""; imgs\[i\]\.src=pic_id; break') { throw 'Removing a binary must refresh every matching image.' }

# Compare the actual production query with the original ancestor-based guard
# on MSXML 6. The predicates intentionally include all namespaces.
$match = [regex]::Match($source, 'var unsafeNodes = dom\.selectSingleNode\("([^"]+)"\);')
if (!$match.Success) { throw 'Could not extract the production unsafe structure query.' }
$referenceQuery = "//*[local-name()='p' and ancestor::*[local-name()='p' or local-name()='subtitle' or local-name()='strong' or local-name()='emphasis' or local-name()='sub' or local-name()='sup' or local-name()='a' or local-name()='style' or local-name()='strikethrough' or local-name()='code']] | //@*[local-name()='href' and namespace-uri()!='http://www.w3.org/1999/xlink']"
$xml = New-Object -ComObject 'Msxml2.DOMDocument.6.0'
$xml.async = $false
$xml.preserveWhiteSpace = $true
$xml.setProperty('SelectionLanguage', 'XPath')
$fixtures = @(
    @{ Content = '<section><p>A<strong>B</strong>C</p><p>D</p><a xlink:href="#id"/></section>'; Unsafe = $false },
    @{ Content = '<p>text<!-- <p> --> <![CDATA[<p>]]></p>'; Unsafe = $false },
    @{ Content = '<section><a href="#id"/></section>'; Unsafe = $true },
    @{ Content = '<section><a q:href="#id"/></section>'; Unsafe = $true },
    @{ Content = '<q:p><section><q:p/></section></q:p>'; Unsafe = $true },
    @{ Content = '<section><q:p><emphasis>text</emphasis></q:p></section>'; Unsafe = $false }
)
foreach ($container in @('p','subtitle','strong','emphasis','sub','sup','a','style','strikethrough','code')) {
    $fixtures += @{ Content = "<$container><section><p>nested</p></section></$container>"; Unsafe = $true }
    $fixtures += @{ Content = "<$container><span>no paragraph</span></$container>"; Unsafe = $false }
}
foreach ($fixture in $fixtures) {
    if (!$xml.loadXML('<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0" xmlns:q="urn:test" xmlns:xlink="http://www.w3.org/1999/xlink">' + $fixture.Content + '</FictionBook>')) {
        throw 'Invalid unsafe structure test fixture.'
    }
    $reference = $null -ne $xml.selectSingleNode($referenceQuery)
    $candidate = $null -ne $xml.selectSingleNode($match.Groups[1].Value)
    if ($reference -ne $fixture.Unsafe -or $candidate -ne $reference) {
        throw "Unsafe structure XPath result changed: $($fixture.Content)"
    }
}
[void][Runtime.InteropServices.Marshal]::FinalReleaseComObject($xml)

if(-not (Get-Command cscript.exe -ErrorAction SilentlyContinue)) { throw 'Windows Script Host cscript.exe is required for the main.js behavioral test.' }
$runner = Join-Path $env:TEMP ('fbe-main-js-reliability-{0}.js' -f [guid]::NewGuid().ToString('N'))
try {
    # main.js contains localized strings.  UTF-16 with BOM is the deterministic
    # input format for cscript.exe and avoids depending on the active ANSI page.
    $runnerScript = @'
var timerId=0, timers={}, clearedTimers=[], messages=[], statusText="", previewCalls=[], fullCalls=[], xslTemplateCreates=0, xslDomCreates=0;
function assert(condition, message) { if(!condition) { WScript.Echo("FAIL: "+message); WScript.Quit(1); } }
function element(id) { return { id:id, style:{}, src:"", width:0, height:0, innerHTML:"", innerText:"", className:"", children:[], all:{}, appendChild:function(child){ this.children.push(child); child.parentElement=this; }, insertAdjacentElement:function(where, child){ this.inserted=child; child.parentElement=this; }, removeNode:function(){ if(this.collection) for(var n=0;n<this.collection.length;n++) if(this.collection[n]===this) { this.collection.splice(n,1); break; } } }; }
var elements={};
elements.prevImgPanel=element("prevImgPanel"); elements.prevImg=element("prevImg");
elements.fullImgPanel=element("fullImgPanel"); elements.fullImg=element("fullImg");
elements.css=element("css"); elements.css.href="main.css";
elements.fbw_body=element("fbw_body"); elements.fbw_body.innerHTML="BODY BEFORE XSL FAILURE";
elements.fbw_desc=element("fbw_desc"); elements.fbw_desc.innerHTML="DESC BEFORE XSL FAILURE";
var cleanupDivs=[];
var selectionRange={ text:"", htmlText:"", pasteHTML:function(value){this.pasted=value;}, parentElement:function(){return null;} };
var document={
  all:{ binobj:{getElementsByTagName:function(){return [];}}, tags:function(name){return name=="DIV" ? cleanupDivs : [];} },
  body:{scrollTop:0}, documentElement:{clientWidth:800,clientHeight:600,scrollTop:0,scrollLeft:0},
  selection:{type:"Text",empty:function(){},createRange:function(){return selectionRange;}},
  getElementById:function(id){return elements[id] || null;}, getElementsByTagName:function(){return [];},
  createElement:function(name){ return element(name); }
};
var window={ event:null, onerror:null, external:{
  TraceScript:function(){}, MsgBox:function(text){messages.push(text);}, GetNBSP:function(){return "\u00A0";},
  BeginUndoUnit:function(){}, EndUndoUnit:function(){}, InflateParagraphs:function(){}, inflateBlock:false, GetUUID:function(){return "test-id";},
  GetStylePath:function(){return "C:\\missing-xsl";}
}, setTimeout:function(callback){var id=++timerId; timers[id]=callback; return id;}, clearTimeout:function(id){clearedTimers.push(id); delete timers[id];} };
var event={srcElement:{offsetHeight:20},clientX:400,clientY:300};
var xslScenario="missing";
function ActiveXObject(name) {
  if(name=="Msxml2.DOMDocument.6.0") return { async:false, preserveWhiteSpace:false, parseError:{errorCode:0}, firstChild:null, load:function(){ if(xslScenario=="valid") this.firstChild={attributes:{getNamedItem:function(name){return name=="encoding" ? {text:"utf-8"} : null;}}}; return true;}, setProperty:function(){}, selectSingleNode:function(){return null;} };
  if(name=="Msxml2.XSLTemplate.6.0") { xslTemplateCreates++; return { stylesheet:null, createProcessor:function(){return { input:null, output:"", addParameter:function(){}, setStartMode:function(mode){this.mode=mode;}, transform:function(){this.output=this.mode=="description" ? "RECOVERED DESCRIPTION" : "RECOVERED_BODY";} };} }; }
  if(name=="Msxml2.FreeThreadedDOMDocument.6.0") {
	  xslDomCreates++;
    var xsl={ async:false, parseError:{errorCode:0,reason:"",line:0,linepos:0}, documentElement:null, setProperty:function(){}, load:function(){
      if(xslScenario=="missing") { this.parseError={errorCode:1,reason:"XSL file not found",line:0,linepos:0}; return false; }
      if(xslScenario=="broken") { this.parseError={errorCode:2,reason:"Malformed XSL",line:7,linepos:3}; return false; }
      var href={nodeValue:""}; this.documentElement={firstChild:{nodeType:1,nodeName:"xsl:import",attributes:{getNamedItem:function(name){return name=="href" ? href : null;}},nextSibling:null}}; return true;
    } };
    return xsl;
  }
  throw new Error("unexpected ActiveX class: "+name);
}
'@
    # These COM indexed-property writes are valid in MSHTML but not in the
    # standalone JScript parser.  They are irrelevant to the isolated DOM
    # checks below, so normalize only the temporary test copy.
    $runnerSource = $source -replace 'window\.external\.inflateBlock\([^\r\n]*?\)\s*=\s*true;', 'window.external.inflateBlock = true;'
    $runnerSource = $runnerSource.Replace('html.length >= 64 * 1024 * 1024', 'html.length >= 64')
    $runnerSource = $runnerSource.Replace('html.length >= 16 * 1024 * 1024', 'html.length >= 16')
    $runnerSource = $runnerSource.Replace('end - chunkStart >= 1024 * 1024', 'end - chunkStart >= 32')
    $runnerScript += $runnerSource
    $runnerScript += @'

// TextIntoHTML must escape every occurrence, not only the first special char.
assert(TextIntoHTML("&&<><>")=="&amp;&amp;&lt;&gt;&lt;&gt;", "TextIntoHTML escapes repeated ampersands and angle brackets");

// The body processor must see the unmodified document. HTML protection must
// avoid attributes and comments, including a quoted greater-than character.
var originalInput={value:"one  two"}, bodyProbe=element("probe");
var textNode={nodeType:3,nodeValue:"one\uE000\uE000two\u00a0x",previousSibling:null};
var commentNode={nodeType:8,nodeValue:"keep \uE000 comment",previousSibling:textNode};
bodyProbe.lastChild=commentNode;
var whitespaceProc={input:originalInput,output:'<p title="a > b">one  two&#32;x<!-- keep  comment --><em> </em></p>',setStartMode:function(){},transform:function(){assert(this.input.value=="one  two", "XSL sees original whitespace");}};
TransformBodyPreservingSpaces(whitespaceProc, originalInput, bodyProbe);
assert(bodyProbe.innerHTML.indexOf('title="a > b"')>=0 && bodyProbe.innerHTML.indexOf('<!-- keep  comment -->')>=0, "HTML attributes and comments are unchanged");
assert(bodyProbe.innerHTML.indexOf('one  two')<0 && bodyProbe.innerHTML.indexOf('&#32;')<0, "HTML text spaces are protected");
assert(textNode.nodeValue=="one  two\u00a0x" && commentNode.nodeValue=="keep \uE000 comment", "Restore text spaces without changing NBSP or comments");
whitespaceProc.output="<p title='x> a  b' data-x=\"y>' z\">one  two</p><a title='unclosed > <p>tail  text";
TransformBodyPreservingSpaces(whitespaceProc, originalInput, bodyProbe);
assert(bodyProbe.innerHTML==="<p title='x> a  b' data-x=\"y>' z\">one\uE000\uE000two</p><a title='unclosed > <p>tail  text",
  "Quoted tag delimiters and an incomplete trailing tag keep their exact boundaries");
whitespaceProc.output="<";
TransformBodyPreservingSpaces(whitespaceProc, originalInput, bodyProbe);
assert(bodyProbe.innerHTML==="<", "An empty trailing tag consumes the complete input");

var chunkProbe=element("chunk body"), inserted=[], released=0, childGroups=[];
chunkProbe.insertAdjacentHTML=function(where, html) {
  assert(where=="beforeEnd", "Top-level fragments append in document order");
  inserted.push(html);
  if(html.indexOf('<div class="body"')==0) {
    var fragments=[];
    childGroups.push(fragments);
    this.lastChild={insertAdjacentHTML:function(where, fragment) {
      assert(where=="beforeEnd", "Body fragments append in document order");
      fragments.push(fragment);
    }};
  }
};
var annotation='<div class="annotation"><p>Annotation</p></div>';
var sectionA='<div class="section"><p>A</p><table><tr><td>T</td></tr></table></div>';
var sectionB='<div class="section"><p><em>B</em></p></div>';
var sectionC='<div class="section"><p>C</p></div>';
whitespaceProc.output=annotation+'<div class="body" fbname="one">'+sectionA+'<!-- boundary -->'+sectionB+
  '</div><div class="body" fbname="notes">'+sectionC+'</div>';
var restoredBoundaryComment = null;
elements['\uE000fbe-comment-0']={parentNode:{replaceChild:function(comment){restoredBoundaryComment=comment.nodeValue;}}};
document.createComment=function(value){return {nodeType:8,nodeValue:value};};
TransformBodyPreservingSpaces(whitespaceProc, originalInput, chunkProbe, function(){released++;});
assert(released==1 && inserted[0]==annotation && childGroups.length==2, "Large owned input releases XML and keeps separate body wrappers");
assert(childGroups[0][0]==sectionA && childGroups[0][1]=='<span id="\uE000fbe-comment-0"></span>'+sectionB &&
  childGroups[1][0]==sectionC && restoredBoundaryComment==" boundary ", "Chunk boundaries preserve complete sections, tables and intervening comments");
delete elements['\uE000fbe-comment-0'];

inserted.length=0;
var unsupported=annotation+'<div class="body">'+sectionA+'<span>inline</span>'+sectionB+'</div>';
whitespaceProc.output=unsupported;
TransformBodyPreservingSpaces(whitespaceProc, originalInput, chunkProbe, function(){released++;});
assert(released==1 && inserted.length==0 && chunkProbe.innerHTML==unsupported,
  "An unsupported body child uses the whole HTML without releasing XML");

var oldRestoreBodySpaces=window.external._RestoreBodySpaces, deferredRestoreCalls=0;
window.external._RestoreBodySpaces=function(){deferredRestoreCalls++;};
var stages={}, stagedRelease=0;
whitespaceProc.output='<div class="body">'+sectionA+sectionB+'</div>';
TransformBodyPreservingSpaces(whitespaceProc, originalInput, chunkProbe, function(){stagedRelease++;}, false, stages);
assert(stages.body===chunkProbe && stages.spaceMarker.length===1 && stagedRelease===1 && deferredRestoreCalls===0,
  "Chunked loading releases owned XML and defers native whitespace restoration");

// A Source transition must release the XSL processor output but keep the input
// DOM and reverse-selection mapping available after chunked body insertion.
inserted.length=0; childGroups.length=0;
var resetCalls=0, sourceInput={value:"source survives"};
var sourceProc={input:sourceInput,output:annotation+'<div class="body">'+sectionA+sectionB+'</div>',
  setStartMode:function(){},transform:function(){},reset:function(){resetCalls++;this.output="";this.input=null;}};
TransformBodyPreservingSpaces(sourceProc, sourceInput, chunkProbe, null, true);
assert(resetCalls==1 && sourceInput.value=="source survives" && inserted[0]==annotation &&
  childGroups[0][0]==sectionA && childGroups[0][1]==sectionB && deferredRestoreCalls==1,
  "Large Source transition preserves the XML snapshot, complete sections and native spaces");
deferredRestoreCalls=0;

var smallFileBody=element("small file"), smallFileStages={};
var smallFileText={nodeType:3,nodeValue:"x\uE000\uE000y",previousSibling:null};
smallFileBody.lastChild=smallFileText;
whitespaceProc.output="<p>x  y</p>";
TransformBodyPreservingSpaces(whitespaceProc, originalInput, smallFileBody, null, false, smallFileStages);
assert(smallFileText.nodeValue==="x  y" && !smallFileStages.body && deferredRestoreCalls===0,
  "An ordinary file open restores spaces in JScript without deferring the body");

var largeFileStages={};
whitespaceProc.output='<p class="large">x  y</p>';
TransformBodyPreservingSpaces(whitespaceProc, originalInput, smallFileBody, null, false, largeFileStages);
assert(!largeFileStages.body && deferredRestoreCalls===1,
  "Large unchunked HTML still restores spaces through the native helper");
window.external._RestoreBodySpaces=oldRestoreBodySpaces;

// Switching editor modes must select the matching stylesheet and be reversible.
apiSetFastMode(true); assert(elements.css.href=="main_fast.css", "Fast Mode selects its stylesheet");
apiSetFastMode(false); assert(elements.css.href=="main.css", "Normal Mode restores its stylesheet");
var previousGetAttribute=elements.css.getAttribute;
elements.css.href="file:///runtime/main.css";
elements.css.getAttribute=function(name, flags) {
  assert(name=="href" && flags==2, "Use the literal stylesheet path");
  return "main.css";
};
apiSetFastMode(false);
assert(elements.css.href=="file:///runtime/main.css", "The active stylesheet is not reloaded");
elements.css.getAttribute=previousGetAttribute;
elements.css.href="main.css";

// A blank cover does nothing; preview and full image take distinct paths.
var cover={getElementsByTagName:function(){return [{value:""}];}};
var realShowPrevImage=ShowPrevImage;
ShowPrevImage=function(source){previewCalls.push(source);}; ShowFullImage=function(source){fullCalls.push(source);};
ShowCoverImage(cover, false); assert(previewCalls.length==0 && fullCalls.length==0, "blank cover must not open an image");
cover={getElementsByTagName:function(){return [{value:"#cover.png"}];}};
ShowCoverImage(cover, false); ShowCoverImage(cover, true);
assert(previewCalls[0]=="fbw-internal:#cover.png" && fullCalls[0]=="fbw-internal:#cover.png", "cover preview and full image use their intended handlers");

// Restore real preview handlers and prove that leaving before the delay cancels it.
ShowPrevImage=realShowPrevImage;
ImagesInfo=[{src:"fbw-internal:#cover.png",width:100,height:80}];
ShowPrevImage("fbw-internal:#cover.png");
assert(prevImageShowTimer!=null && elements.prevImgPanel.style.visibility!="visible", "preview is delayed");
var scheduledPreview=prevImageShowTimer; HidePrevImage();
assert(prevImageShowTimer==null && clearedTimers[clearedTimers.length-1]==scheduledPreview && elements.prevImgPanel.style.visibility=="hidden", "preview timer is cancelled on mouse leave");

// apiCleanUp walks MSHTML's live collection backwards, so adjacent nodes survive no iteration skip.
cleanupDivs=[element("first"),element("second"),element("other")];
cleanupDivs[0].className="drop"; cleanupDivs[1].className="drop"; cleanupDivs[2].className="keep";
for(var cleanupIndex=0;cleanupIndex<cleanupDivs.length;cleanupIndex++) cleanupDivs[cleanupIndex].collection=cleanupDivs;
apiCleanUp("drop"); assert(cleanupDivs.length==1 && cleanupDivs[0].className=="keep", "apiCleanUp removes neighboring matching elements");

// AddTitle accepts an empty supported container and creates an empty title paragraph.
var emptyBody=element("empty-body"); emptyBody.tagName="DIV"; emptyBody.className="body"; emptyBody.firstChild=null; emptyBody.innerText="";
selectionRange.text=""; selectionRange.htmlText="";
GoTo=function(){};
AddTitle(emptyBody, false);
assert(emptyBody.inserted && emptyBody.inserted.className=="title" && emptyBody.inserted.children.length==1, "AddTitle inserts an empty title into an empty container");

// The author-tag loop must compare actual tag values, not array indexes.
var epigraphContainer=element("section"); epigraphContainer.tagName="DIV"; epigraphContainer.className="section"; epigraphContainer.firstChild=null;
var sourceParagraph={innerText:"quote",innerHTML:"quote",children:[{tagName:"EM"}],all:[]};
var authorParagraph={innerText:"author",innerHTML:"author",children:[],all:[{innerText:"author",tagName:"EM"}]};
var parsedParagraphs=[sourceParagraph,authorParagraph], createCount=0;
document.createElement=function(name){ var node=element(name); if(name=="DIV" && createCount++==0) node.getElementsByTagName=function(tag){return tag=="P" ? parsedParagraphs : [];}; return node; };
selectionRange.text="quote\r\nauthor"; selectionRange.htmlText="<P>quote</P><P>author</P>";
GoToEndOfElement=function(){}; InflateIt=function(){};
AddEpigraph(epigraphContainer, false);
assert(epigraphContainer.inserted && epigraphContainer.inserted.children.length==2 && epigraphContainer.inserted.children[1].className!="text-author", "AddEpigraph compares collected tag names rather than their indexes");

// The grouped BODY state receives ancestor-derived context: a caret inside
// SPAN.code must latch Code and disable block-image commands without asking
// MSHTML for another selection container/range.
var commandContainer=element("command-paragraph"); commandContainer.tagName="P";
var codeSpan=element("code-span"); codeSpan.tagName="SPAN"; codeSpan.className="code"; codeSpan.parentElement=commandContainer;
var savedAddTitle=AddTitle, savedCloneContainer=CloneContainer, savedStyleNormal=StyleNormal, savedStyleSubtitle=StyleSubtitle, savedStyleTextAuthor=StyleTextAuthor;
var savedInsImage=InsImage, savedInsInlineImage=InsInlineImage, savedAddImage=AddImage, savedAddEpigraph=AddEpigraph, savedAddAnnotation=AddAnnotation, savedAddTA=AddTA, savedMergeContainers=MergeContainers, savedRemoveOuterContainer=RemoveOuterContainer, savedStyleCode=StyleCode;
AddTitle=CloneContainer=StyleNormal=StyleSubtitle=StyleTextAuthor=AddEpigraph=AddAnnotation=AddTA=MergeContainers=RemoveOuterContainer=function(){return false;};
InsImage=InsInlineImage=AddImage=StyleCode=function(){return true;};
var codeCaretState=GetBodyCommandState(commandContainer, true, true);
assert((codeCaretState & 16384)!=0 && (codeCaretState & 8192)!=0, "SPAN.code caret latches Code state");
assert((codeCaretState & 32)==0 && (codeCaretState & 128)==0, "SPAN.code caret disables block image commands");
var plainSpanState=GetBodyCommandState(commandContainer, false, true);
assert((plainSpanState & 16384)==0 && (plainSpanState & 32)==0 && (plainSpanState & 128)==0, "plain SPAN selection preserves image guard without latching Code");
var plainState=GetBodyCommandState(commandContainer, false, false);
assert((plainState & 32)!=0 && (plainState & 128)!=0, "plain caret keeps block image commands available");

// MSHTML selects a table as a ControlRange when its move handle is clicked.
// The Code command-state predicate must not call TextRange.duplicate() on it.
var selectedSection={tagName:'DIV',className:'section'};
var controlRange={length:1,item:function(){return {tagName:'TABLE'};}};
StyleCode=savedStyleCode;
assert(StyleCode(true,selectedSection,controlRange)===false, 'table ControlRange disables Code without a script error');
var textRange={duplicate:function(){return {collapse:function(){},parentElement:function(){return {tagName:'P',parentElement:selectedSection};}};},collapse:function(){},parentElement:function(){return {tagName:'P',parentElement:selectedSection};}};
assert(StyleCode(true,selectedSection,textRange)===true, 'text range retains the supported Code command');
var createRangeBeforeControlSelection=document.selection.createRange;
document.selection.createRange=function(){return controlRange;};
assert((GetBodyCommandState(selectedSection,false,false) & 8192)===0, 'table ControlRange refresh leaves Code disabled');
document.selection.createRange=createRangeBeforeControlSelection;
AddTitle=savedAddTitle; CloneContainer=savedCloneContainer; StyleNormal=savedStyleNormal; StyleSubtitle=savedStyleSubtitle; StyleTextAuthor=savedStyleTextAuthor;
InsImage=savedInsImage; InsInlineImage=savedInsInlineImage; AddImage=savedAddImage; AddEpigraph=savedAddEpigraph; AddAnnotation=savedAddAnnotation; AddTA=savedAddTA; MergeContainers=savedMergeContainers; RemoveOuterContainer=savedRemoveOuterContainer;

// Distinct missing and malformed XSL errors fail inside apiLoadFB2 without a
// second JS exception, restore CSS, and leave the rendered editor DOM intact.
function assertXslFailure(scenario, expectedError) {
  messages.length=0; elements.css.href="main.css"; elements.fbw_body.innerHTML="BODY BEFORE XSL FAILURE"; elements.fbw_desc.innerHTML="DESC BEFORE XSL FAILURE";
  xslScenario=scenario;
  var result=apiLoadFB2(scenario+".fb2", "english");
  assert(result===false, scenario+" XSL must report a controlled load failure");
  assert(messages.length==2, scenario+" XSL reports the XSL problem and the controlled Body-mode failure only");
  assert(messages[0].indexOf(expectedError)!=-1, scenario+" XSL reports its own parse error");
  assert(elements.css.href=="main.css", scenario+" XSL restores CSS after failure");
  assert(elements.fbw_body.innerHTML=="BODY BEFORE XSL FAILURE" && elements.fbw_desc.innerHTML=="DESC BEFORE XSL FAILURE", scenario+" XSL leaves the editor DOM intact");
}
assertXslFailure("missing", "XSL file not found");
assertXslFailure("broken", "Malformed XSL");

// A later valid load must not inherit the failed XSL load's disabled CSS or
// editor state.  Stub only unrelated DOM setup helpers in this isolated test.
PutBinaries=function(){}; SetupDescription=function(){}; InitDescriptionUI=function(){}; HideNotePreview=function(){}; InitNotePreview=function(){}; ShowDescElements=function(){return true;}; apiShowDesc=function(){return true;};
elements.fbw_desc.all.diID={value:"original-id"};
messages.length=0; xslScenario="valid";
assert(apiLoadFB2("valid.fb2", "english")=="utf-8", "a valid document returns its encoding after an XSL failure");
var originalTransform=TransformXML;
TransformXML=function(){TraceScript("J590","operation=body.innerHTML");throw {number:-2146828281,message:"Out of memory"};};
assert(apiLoadFB2("valid.fb2", "english")===false, "DOM allocation failure reports an ordinary document load failure");
assert(apiGetDiagnosticFailureStage()=="J590", "DOM allocation failure keeps its original stage");
assert(elements.css.href=="main.css", "DOM allocation failure restores the stylesheet");
var originalLoadFromDom=LoadFromDOM;
LoadFromDOM=function(){TraceScript("J590","operation=body.innerHTML");throw {number:-2147024882,message:"Out of memory"};};
window.external.SetStatusBarText=function(text){statusText=text;};
assert(apiApplySourceBody({}, "english")===false, "Source-to-Body allocation failure returns a rejected transition");
assert(apiGetDiagnosticFailureStage()=="J590", "Source-to-Body allocation failure keeps its original stage");
assert(messages.length==0, "Source-to-Body allocation failure does not show a JScript modal dialog");
assert(statusText==="Out of memory", "Source-to-Body allocation failure reports the reason in the status bar");
LoadFromDOM=function(){return false;};
assert(apiApplySourceBody({}, "english")===false, "A rejected Source body conversion preserves its failure result");
LoadFromDOM=originalLoadFromDom;
TransformXML=originalTransform;
var renderedSource=element("source-probe");
renderedSource.innerHTML="previous";
var sourceHtml="<p>two  spaces</p>";
var sourceProcessor={
  output:sourceHtml,
  transform:function(){},
  setStartMode:function(){},
  reset:function(){assert(renderedSource.innerHTML=="previous", "Source transform output is released before changing HTML"); this.output="";}
};
var originalSourceRestore=window.external._RestoreBodySpaces;
window.external._RestoreBodySpaces=function(body, marker){body.innerHTML=body.innerHTML.split(marker).join(" ");};
TransformBodyPreservingSpaces(sourceProcessor, {}, renderedSource, null, true);
window.external._RestoreBodySpaces=originalSourceRestore;
assert(sourceProcessor.output==="" && renderedSource.innerHTML===sourceHtml, "Source buffer release preserves rendered markup and repeated spaces");
assert(messages.length==0, "a valid document after XSL recovery reports no error");
assert(elements.css.href=="main.css", "a valid document after XSL recovery keeps CSS restored");

var stagedSteps=[], savedFinishBody=FinishBodyTransform, savedFinishDocument=FinishDocumentTransform;
LoadFromDOM=function(dom, language, releaseInput, sourceTransition, pending) {
  assert(releaseInput && !sourceTransition && pending, "Only the native file loader requests staged loading");
  pending.body=chunkProbe;
  pending.spaceMarker="\uE000";
  pending.commentAnchors=[];
  return true;
};
window.external._RestoreBodySpaces=function(){throw new Error("Staged file loading must restore spaces outside JScript");};
FinishBodyTransform=function(body){assert(body===chunkProbe, "The continuation finalizes the staged body"); stagedSteps.push("body");};
FinishDocumentTransform=function(anchors, dom) {
  assert(anchors.length===0 && dom===null, "The continuation reuses captured anchors without retaining XML");
  stagedSteps.push("document");
  return true;
};
assert(apiLoadFB2("valid.fb2", "english", null, true)==="\u0001FBE pending\uE000", "The first call reports a pending document and its marker");
assert(elements.css.href==="" && stagedSteps.length===0, "The first call leaves CSS disabled and defers finalization");
assert(apiContinueLoadFB2()===false && stagedSteps.length===0, "The continuation needs the native phase result");
assert(apiContinueLoadFB2(0)==="utf-8" && stagedSteps.join(",")==="body,document", "The continuation finalizes the document and returns its encoding");
assert(elements.css.href==="main.css" && apiContinueLoadFB2(0)===false, "The successful continuation restores CSS and consumes pending state");
assert(apiLoadFB2("valid.fb2", "english", null, true)==="\u0001FBE pending\uE000", "A subsequent load can be staged again");
assert(apiContinueLoadFB2(-2147024882)===false && apiGetDiagnosticFailureStage()==="J591", "A native allocation failure preserves its diagnostic stage");
assert(elements.css.href==="main.css" && apiContinueLoadFB2(0)===false && stagedSteps.length===2, "The failed continuation restores CSS, consumes pending state and skips finalization");
window.external._RestoreBodySpaces=oldRestoreBodySpaces;
LoadFromDOM=originalLoadFromDom;
FinishBodyTransform=savedFinishBody;
FinishDocumentTransform=savedFinishDocument;
assert(elements.fbw_body.innerHTML=="RECOVERED_BODY" && elements.fbw_desc.innerHTML=="RECOVERED DESCRIPTION", "a valid document after XSL recovery replaces the editor DOM");
var importedBook=new ActiveXObject("Msxml2.DOMDocument.6.0");
importedBook.load("import-probe.fb2");
importedBook.load=function(){throw new Error("imported document was reloaded");};
var importTransformCalls=0;
LoadFromDOM=function(book, lang, ownsInput, sourceTransition, stages) {
  assert(book===importedBook && lang==="english" && !ownsInput && !sourceTransition && !stages,
         "Import transforms the existing DOM synchronously without taking ownership");
  importTransformCalls++;
  return true;
};
assert(apiLoadImportedFB2(importedBook, "english")==="utf-8" && importTransformCalls===1 && elements.css.href==="main.css",
       "Import uses its original parsed DOM and restores CSS");
LoadFromDOM=originalLoadFromDom;
elements.fbw_desc.all.diID.value="kept-id";
elements.fbw_desc.all.diProgs={value:"Original program"};
elements.fbw_desc.all.diVersion={value:""};
assert(apiLoadFB2("C:\\books\\blank.fb2", "english")=="utf-8" && elements.fbw_desc.all.diID.value=="kept-id", "ordinary book named blank.fb2 keeps its ID");
assert(apiLoadFB2("C:\\missing-xsl\\blank.fb2", "english")=="utf-8" &&
       elements.fbw_desc.all.diID.value=="kept-id" && elements.fbw_desc.all.diProgs.value=="Original program" &&
       elements.fbw_desc.all.diVersion.value=="", "opening the shipped template as an existing book keeps its metadata");
assert(apiLoadFB2("C:\\missing-xsl\\blank.fb2", "english", null, false, "FBE test build")=="utf-8" &&
       elements.fbw_desc.all.diID.value=="test-id" && elements.fbw_desc.all.diProgs.value=="FBE test build" &&
       elements.fbw_desc.all.diVersion.value=="1.0", "the explicit New document request initializes metadata");

// A successful template is immutable after assignment.  Reuse it only for the
// same stylesheet path and language; another language receives its own DOM and
// template.
xslScenario="valid"; xslTemplateCreates=0; xslDomCreates=0; xsltTemplateCache={};
var englishFirst=LoadXSL("C:\\styles\\fb2.xsl", "english");
var englishSecond=LoadXSL("C:\\styles\\fb2.xsl", "english");
var russian=LoadXSL("C:\\styles\\fb2.xsl", "russian");
assert(englishFirst===englishSecond && englishFirst!==russian, "XSL cache is keyed by stylesheet path and language");
assert(xslTemplateCreates==2 && xslDomCreates==2, "XSL cache builds each path/language template once");
WScript.Echo("main.js behavioral reliability test passed.");
'@
    [IO.File]::WriteAllText($runner, $runnerScript, [Text.Encoding]::Unicode)
    $output = & cscript.exe //nologo $runner
    $outputText = [string]($output -join "`n")
    if($LASTEXITCODE -ne 0) { throw "main.js behavioral JScript test failed: $outputText" }
    if($outputText -notmatch 'main\.js behavioral reliability test passed') { throw 'main.js behavioral JScript test produced no success marker.' }
}
finally {
    Remove-Item -LiteralPath $runner -Force -ErrorAction SilentlyContinue
}
Write-Host 'main.js reliability contracts passed.'
