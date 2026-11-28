//Скрипт «Создать сноски или комментарии из выделенных абзацев»
//Автор Sclex
//Версия 4.4.1 для FBE Next — автор версии sklart.
//Предпросмотр и отказ от создания сносок или комментариев сохраняют выделение и историю отмены.

var notesFromSelectedParagraphs_versionNum="4.4.1";

function Run() {
 var dialogWidth="700px";
 var dialogHeight="380px";
 var fbwBody=document.getElementById("fbw_body");
 var coll=new Object();
 coll["fbwBody"]=fbwBody;
 coll["mainDocument"]=document;
 coll["window"]=window;
 coll["versionNum"]=notesFromSelectedParagraphs_versionNum;
 var modes=window.showModelessDialog("HTML/Создать сноски или комментарии из выделенных абзацев - задание параметров.htm",coll,
     "dialogHeight: "+dialogHeight+"; dialogWidth: "+dialogWidth+"; "+
     "center: Yes; help: No; resizable: Yes; status: No;");
}
