// Скрипт "Показать все-все таблицы в HTML-виде v.1.3"
// автор - stokber, (сентябрь, 2025).

function Run() {

                    ///НАСТРОЙКИ
    var display = 0; // 0 - показывать в IE, 1 - в браузере по умолчанию.
 
    // путь для показа в браузере по умолчанию:
    if (display == 1) {
       // путь для временного html-файла создаваемого для вашего браузера по умолчанию (HTML/temp.html):
       var filePatch = document.location.href.replace("file:///", "").replace(/%20/g," ").replace(/main\.html/, "HTML/temp.html");
       // или указать любой другой путь, например:
       // var filePatch = "C:\\temp.html"; // Следует иметь ввиду, что скрипт не создаёт новых директорий. Все папки, как и диски указанные в этой переменной, должны реально существовать.
	}
    // ================================

    var name = "Показать все-все таблицы в HTML-виде";
    var ver = "1.3";
    var fbwBody = document.getElementById("fbw_body");
    function formatLegacyTables(str) {

        // удаляем все бесполезные для нашей задачи,
        // но глючащие id-ы и fbstyle:
        str = str.replace(/(<(?:P|DIV)) id=["]?[\w]+["]?( class)/gi, "$1$2");
        str = str.replace(/(<[^>]+?) fbstyle=[\"]?\w+[\"]?([^>]*?>)/gi, "$1$2");
        // оставляем только таблицы:
        var str = str.replace(new RegExp("^(?!<(DIV class=(table|tr)|P class=t[hd])[^>]*>).*?(\\\r\\\n|$)", "gm"), "");
        // определяем количество таблиц для инфостроки:
        var countTable = (str.match(/<DIV class=table>/g) || []).length;
        // добавляем строки Табл.:
        var str = str.replace(new RegExp("<DIV class=table[^>]*>", "g"), "<P>Табл.</P>\r\n$&");
        // неразр. пр.:
        str = str.replace(/&nbsp;|[□▫◦]/g, " ");
        //убираем префиксы fb:
        str = str.replace(/fb((?:valign|align|colspan|rowspan)=)(?=[^>]*?>)/ig, "$1"); // !!!
        // Преобразуем:
        //ячейки:
        str = str.replace(/<P class=(td[^>]*?)>([\s\S]*?)<\/P>/ig, "<$1>$2</td>");
        // ячейки-заголовоки:
        str = str.replace(/<P class=(th[^>]*?)>(.*?)<\/P>/ig, "<$1>$2</th>");
        // строки:
        str = str.replace(/<DIV class=(tr[^>]*)>([\s\S]+?)<\/DIV>/igm, "<$1>$2</tr>");
        //таблицу:
        str = str.replace(/<DIV class=table>([\s\S]+?)<\/DIV>/igm, "<table>$1</table>");
        // инфострока Табл.:
        for (var i = 1; i <= countTable; i++) {
            str = str.replace(new RegExp("<P>Табл.</P>", ""), "<P>Табл. " + i + " из " + countTable + "</P>");
        }
        // интервал между таблицами:
        str = str.replace(/<\/table>/ig, "$&<BR><BR><BR><BR>");

        return str;
    }

    var str = fbwBody.innerHTML;
    var tables = [];
    var nativeTables = fbwBody.getElementsByTagName("TABLE");
    for (var n = 0; n < nativeTables.length; n++) {
        var nativeTable = nativeTables[n];
        if ((" " + nativeTable.className + " ").indexOf(" table ") != -1) {
            tables.push({ index: nativeTable.sourceIndex, html: nativeTable.outerHTML + "<BR><BR><BR><BR>" });
        }
    }

    if (tables.length) {
        var divisions = fbwBody.getElementsByTagName("DIV");
        for (n = 0; n < divisions.length; n++) {
            var division = divisions[n];
            if (division.className == "table") {
                var legacyHtml = formatLegacyTables(division.outerHTML);
                if (/<\/table>/i.test(legacyHtml)) {
                    legacyHtml = legacyHtml.replace(/^<P>Табл\. 1 из 1<\/P>\r?\n?/, "");
                    tables.push({ index: division.sourceIndex, html: legacyHtml });
                }
            }
        }
        tables.sort(function (first, second) { return first.index - second.index; });
        str = "";
        for (n = 0; n < tables.length; n++) {
            str += "<P>Табл. " + (n + 1) + " из " + tables.length + "</P>" + tables[n].html;
        }
    } else {
        str = formatLegacyTables(str);
    }

    if (!str) {
        alert("В документе таблиц не найдено!\n\nСкрипт '" + name + "' v." + ver + ".");
        return;
    }

    function MyMsgWindow(str) {
        var reportStyle = "";
        var dark = document.getElementById("fbe-runtime-dark-scrollbar-theme");
        var description = document.getElementById("fbw_desc");
        if (dark && dark.styleSheet && dark.styleSheet.rules.length && description) {
            var colours = description.currentStyle;
            var rgb = /^#[0-9a-f]{6}$/i;
            if (rgb.test(colours.color) && rgb.test(colours.backgroundColor))
                reportStyle = "<style>body{color:" + colours.color + ";background-color:" + colours.backgroundColor +
                    ";} table,th,td,tr{border-color:" + colours.color + ";} a{color:" + colours.color + ";}</style>";
        }
        var MsgWindow = window.open("HTML/Показать таблицы в HTML-виде.html", null, "status=no,toolbar=no,menubar=no,location=no,scrollbars=yes,resizable=yes");
        MsgWindow.document.body.innerHTML = reportStyle + str;
    }

    // --------------------------------------------------------
    function WriteFile() {

        var shell = new ActiveXObject("WScript.Shell");
        var pref = '<html><head><meta http-equiv="Content-Type" content="text/html; charset=windows-1251"><meta http-equiv="MSThemeCompatible" content="yes"><title> :: Таблицы в виде HTML :: </title><style type="text/css">body{ color: #000000; font-family: Arial Unicode MS, Candara, Verdana, Arial, Tahoma, Arial, sans-serif; font-size: 10px; text-align:justify;background-color:#FFFFFF; }table {margin-left: 25px;margin-right: auto;margin-top: 25px;margin-bottom: auto;}table, th, td, tr {border: 1px solid black;border-collapse: collapse;padding-left: 15px;padding-right: 15px;padding-bottom: 5px;padding-top: 5px;}</style></head><body>'
        var suf = "</body></html>";
        str = pref + str + suf;
        var fso = new ActiveXObject("Scripting.FileSystemObject");
        var fh = fso.CreateTextFile(filePatch, true);
        fh.WriteLine(str);
        fh.Close();
        shell.Run("\""+filePatch+"\"");
        // ========================================
    }
    // для показа в IE:
    if (display == 0) {
        MyMsgWindow(str);
    }
    // для показа в браузере по умолчанию:
    if (display == 1) {
        WriteFile();
    }

}
