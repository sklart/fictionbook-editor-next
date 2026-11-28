var root=document.getElementById("fbw_body"), names=["notes-existing","comments-new","notes-noop","selected-cancel","selected-create"];
var mode, before, after, report, messages, answers, marker, kind, cleanNoop;
window.sclexTestAlert=function(message) { messages.push(String(message)); };
window.sclexTestConfirm=function() { return answers.shift() || false; };
window.__notesCount=function() {
 var external=window.external, original=root.outerHTML;
 messages=[]; answers=[];
 cleanNoop=!external.IsDocumentModified();
 runDialog(24,{radio40:{checked:true},radio34:{checked:true}}, "notes");
 cleanNoop=cleanNoop && !external.IsDocumentModified() && original===root.outerHTML;
 window.external.SetStatusBarText(String(names.length));
};
window.__notesCaseName=function(index) { window.external.SetStatusBarText(names[index]); };
window.__notesSetup=function(index) {
 mode=names[index]; kind=index===1 ? "comments" : "notes"; marker=index===1 ? "*" : "###";
 root.removeAttribute("data-undo-sentinel");
 var textMarker=index===1 ? "## " : "* ";
 var previous=index===0 ? '<P><A class=note href="#n_1">[1]</A> old link</P>' : "";
 root.innerHTML='<DIV class=body><DIV class=section>'+previous+
  '<P id=body-one><STRONG>A &amp; B</STRONG> &lt;xyz&gt;'+(index===2 ? "" : marker)+' tail</P>'+
  '<P id=body-two>A &lt; B'+(index<2 ? marker : "")+' end</P>'+
  (index===2 ? "" : '<P id=source-one>'+(index>=3 ? "" : textMarker)+'Note &amp; &lt;xyz&gt;</P>')+
  (index<2 ? '<P id=source-two>'+textMarker+'Second <EM>note</EM></P>' : "")+'</DIV></DIV>'+
  (index===0 ? '<DIV class=body fbname=notes><DIV class=title><P>Keep title</P></DIV><DIV class=section id=n_1><DIV class=title><P>1</P></DIV><P>Keep existing note</P></DIV></DIV>' : "");
 if(index>=3) {
  var source=document.getElementById("source-one"), range=document.body.createTextRange();
  source.scrollIntoView(true); range.moveToElementText(source); range.select();
 }
 before=root.outerHTML;
 window.external.SetStatusBarText(index===2 || index===3 ? "refusal" : "change");
};
window.__notesSeedHistory=function() {
 window.external.BeginUndoUnit(document,"sentinel");
 try { root.setAttribute("data-undo-sentinel","yes"); }
 finally { window.external.EndUndoUnit(document); }
 before=root.outerHTML;
};
function runDialog(target, controls, kind) {
  controls.notFirstParagraphStr={value:"++"};
  var dialogDocument={getElementById:function(id) { return controls[id] || {checked:false,value:"@"}; }};
  var dialogWindow={dialogArguments:{window:window,versionNum:"test"}};
  var selector=kind==="notes" ? "initVarsForNotes" : "initVarsForComments";
  var start=target===12 ? "createNotes" : "doAll";
  var run=new Function("window","document",dialogSources[target]+"\n"+selector+"();"+start+"();");
  run(dialogWindow,dialogDocument);
}
window.__notesRun=function() {
 messages=[]; answers=mode==="notes-noop" || mode==="selected-cancel" ? [] : [true,true]; report="";
 try {
  var controls={}, target=mode.indexOf("selected-")===0 ? 12 : 24;
  if(target===12) controls.radio7={checked:true};
  else {
   controls[mode==="comments-new" ? "radio5" : "radio40"]={checked:true};
   controls[mode==="comments-new" ? "radio39" : "radio34"]={checked:true};
   controls.matchNotFromBeginning={checked:true};
  }
  runDialog(target, controls, kind);
  after=root.outerHTML;
  if(mode==="notes-noop" || mode==="selected-cancel") {
   if(mode==="notes-noop" && !cleanNoop) throw new Error("no-op changed the clean document state");
   if(after!==before) throw new Error("refused operation changed HTML");
   if(mode==="selected-cancel" && messages.length) throw new Error(messages.join(" / "));
  } else {
   var xml=window.external.GetSourceText(), dom=new ActiveXObject("Msxml2.DOMDocument.6.0");
   dom.async=false;
   if(!window.external.ValidateSourceText(xml)) throw new Error("FB2 schema validation failed: "+window.external.GetLastSourceDiagnostic()+" "+xml);
   if(!dom.loadXML(xml)) throw new Error("invalid FB2 XML: "+dom.parseError.reason);
   dom.setProperty("SelectionNamespaces","xmlns:f='http://www.gribuser.ru/xml/fictionbook/2.0' xmlns:l='http://www.w3.org/1999/xlink'");
   var links=dom.selectNodes("/f:FictionBook/f:body[1]/f:section/f:p/f:a");
   var notes=dom.selectNodes("/f:FictionBook/f:body[@name='"+kind+"']/f:section");
   var expected=mode==="notes-existing" ? 3 : mode==="selected-create" ? 1 : 2;
   if(links.length!==expected || notes.length!==expected) throw new Error("invalid link/note counts "+links.length+"/"+notes.length+" "+xml);
   var seen={};
   for(var i=0;i<links.length;i++) {
    var href=links[i].getAttribute("l:href"), id=href.substring(1);
    if(seen[id] || !dom.selectSingleNode("/f:FictionBook/f:body[@name='"+kind+"']/f:section[@id='"+id+"']")) throw new Error("broken or duplicate target "+id);
    seen[id]=true;
   }
   if((mode==="notes-existing" && xml.indexOf("Keep existing note")<0) ||
      xml.indexOf("<strong>A &amp; B</strong> &lt;xyz&gt;")<0 ||
      xml.indexOf("A &lt; B")<0 || xml.indexOf("Note &amp; &lt;xyz&gt;")<0 ||
      (mode!=="selected-create" && (xml.indexOf("<emphasis>note</emphasis>")<0 ||
      document.getElementById("source-one")))) throw new Error("text/format changed: "+xml);
  }
 } catch(e) { report=String(e.message || e.description || e)+" alerts="+messages.join(" / "); }
 window.external.SetStatusBarText(report ? "0" : "1");
};
window.__notesName=function() { window.external.SetStatusBarText(mode); };
window.__notesDetails=function() { window.external.SetStatusBarText(encodeURIComponent(report)); };
window.__notesSnapshot=function(which) { window.external.SetStatusBarText(root.outerHTML===(which==="before" ? before : after) ? "1" : "0"); };
