function Run() {
    var api = window.external;
    try {
        if (!api.IsDocumentOpen()) throw new Error("Откройте копию FB2 с названием «Черновик».");
        if (api.IsDocumentModified()) throw new Error("Сохраните текущие правки перед предпросмотром.");
        var before = api.GetXML(), xml = api.GetXMLDocument();
        if (!xml) throw new Error(api.GetLastSourceDiagnostic());
        xml.setProperty("SelectionNamespaces", "xmlns:f='http://www.gribuser.ru/xml/fictionbook/2.0'");
        var title = xml.selectSingleNode("/f:FictionBook/f:description/f:title-info/f:book-title");
        if (!title || title.text !== "Черновик")
            return api.ShowTextReport("Предпросмотр", "Ожидается название «Черновик».");
        title.text = "Готово";
        var preview = JSON.parse(api.ShowPreview("Название: Черновик", "Название: Готово",
            '{"title":"Правка метаданных","collapseUnchanged":false}'));
        if (preview.status !== "ok" || preview.simplified || preview.truncated) return preview;
        var answer = JSON.parse(api.ShowMessage("Применить новое название?", "Правка метаданных", "yesnocancel", "question"));
        if (answer.status !== "ok" || answer.button !== "yes") return answer;
        if (api.GetXML() !== before) throw new Error("Книга изменилась после предпросмотра.");
        if (!api.ValidateXMLDocument(xml) || !api.SetXMLDocument(xml, "Название после предпросмотра"))
            throw new Error(api.GetLastSourceDiagnostic());
        return true;
    } catch (error) {
        return api.ShowMessage(String(error.message || error), "Правка метаданных", "ok", "error");
    }
}
