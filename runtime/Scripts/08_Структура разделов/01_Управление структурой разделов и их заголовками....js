function Run() {

 var dialogWidth="640px"; // ширина диалогового окна
 var dialogHeight="540px"; // высота диалогового окна
 var params=new Object();
 var rslt;
 var body=document.getElementById("fbw_body");
 params["fbw_body"]=body;
 params["setSectionStructureHtml"]=SetSectionStructureHtml;
 rslt=window.showModalDialog("HTML/Управление структурой разделов и их заголовками - набор фреймов.html",params,
       "dialogHeight: "+dialogHeight+"; dialogWidth: "+dialogWidth+"; "+
       "center: Yes; help: No; resizable: Yes; status: No;");
 if (rslt) {
  window.external.BeginUndoUnit(document,"section structure editing");
  try {
   SetSectionStructureHtml(body,rslt,true);
   InflateIt(body);
  } finally {
   window.external.EndUndoUnit(document);
  }
 }
}

function SetSectionStructureHtml(target, html, detach) {
 // Trident folds ordinary spaces while parsing innerHTML. Protect text until
 // parsing is complete, as the body loader does. Leave tags and comments intact.
 var marker = "\uE000";
 var searchable = html;
 if (searchable.indexOf("&#") >= 0) {
  searchable = searchable.replace(/&#(x[0-9a-f]+|[0-9]+);/gi, function(entity, number) {
   var code = number.charAt(0).toLowerCase() == "x"
       ? parseInt(number.substring(1), 16) : parseInt(number, 10);
   return code >= 0xE000 && code <= 0xF8FF ? String.fromCharCode(code) : entity;
  });
 }
 if (searchable.indexOf(marker) >= 0) {
  var used = {};
  searchable.replace(/[\uE000-\uF8FF]/g, function(ch) { used[ch] = true; });
  var code = 0xE000;
  while (code <= 0xF8FF && used[String.fromCharCode(code)]) code++;
  marker = code <= 0xF8FF ? String.fromCharCode(code) : "\uE000\uE001\uE002";
  while (searchable.indexOf(marker) >= 0)
   marker = marker.substring(0, marker.length - 1) + "\uE001\uE002";
 }
 var textDepth = 0;
 var protectedHtml = html.replace(/<!--[\s\S]*?-->|<(?:[^<>"']|"[^"]*"|'[^']*')*>|[^<]+/g, function(part) {
  if (part.charAt(0) == "<") {
   var tag = /^<(\/?)(?:p|td|th)\b/i.exec(part);
   if (tag) textDepth = tag[1] ? Math.max(0, textDepth - 1) : textDepth + 1;
   return part;
  }
  return textDepth || /[^ \t\r\n]/.test(part) ? part.replace(/ |&#(?:32|x20);/gi, marker) : part;
 });
 // Restore before attaching to the editable body so that the native Undo
 // unit records the replacement without separate text restoration edits.
 var parsed = detach ? target.ownerDocument.createElement("DIV") : target;
 parsed.innerHTML = protectedHtml;
 if (marker.length == 1) {
  window.external._RestoreBodySpaces(parsed, marker);
 } else {
  var pending = [parsed];
  while (pending.length) {
   var node = pending.pop();
   if (node.nodeType == 3) node.nodeValue = node.nodeValue.split(marker).join(" ");
   else for (var child = node.lastChild; child; child = child.previousSibling) pending.push(child);
  }
 }
 if (detach) {
  target.innerHTML = "";
  for (var first = parsed.firstChild; first; first = parsed.firstChild) target.appendChild(first);
 }
}
