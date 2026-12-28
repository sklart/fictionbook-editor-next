// Applies the editor's runtime palette to the bundled legacy dialogs.
function fbeClassicDialogTheme(source, scope) {
 var colours;
 try {
  // The editor only uses this stylesheet in dark mode, with High Contrast off.
  var dark = source.getElementById("fbe-runtime-dark-scrollbar-theme");
  var description = source.getElementById("fbw_desc");
  if (!dark || !dark.styleSheet || !dark.styleSheet.rules.length || !description) return;
  colours = [description.currentStyle.color, description.currentStyle.backgroundColor];
 } catch (e) {
  return;
 }
 var rgb = /^#[0-9a-f]{6}$/i;
 if (!rgb.test(colours[0]) || !rgb.test(colours[1])) return;
 var text = colours[0], windowColour = colours[1];
 var css = "html,body{color:" + text + ";background-color:" + windowColour + ";}" +
           "a,a.menu_href{color:" + text + ";text-decoration:underline;}" +
           "input,button,select{color:" + text + ";background-color:" + windowColour + ";}" +
           "input:focus,button:focus,a:focus{outline:1px dotted " + text + ";}" +
           "input[disabled],button[disabled]{color:GrayText;}";
 if (scope == "tree") {
  css += ".DHTMLSuite_contextMenu{color:" + text + ";background-color:" + windowColour + ";border-color:" + text + ";}" +
         ".DHTMLSuite_contextMenu a{color:" + text + ";}" +
         ".DHTMLSuite_contextMenu .DHTMLSuite_item_mouseover{background:Highlight;color:HighlightText;}" +
         ".DHTMLSuite_contextMenu .DHTMLSuite_item_mouseover a{color:HighlightText;}";
 }
 var style = document.createElement("style");
 style.type = "text/css";
 document.getElementsByTagName("head")[0].appendChild(style);
 if (style.styleSheet) style.styleSheet.cssText = css;
 else style.appendChild(document.createTextNode(css));
}
