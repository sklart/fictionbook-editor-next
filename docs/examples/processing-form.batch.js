function Run() {
    var api = window.external;
    try {
        var encoding = api.GetScriptSetting("encoding", "UTF-8");
        if (encoding !== "UTF-8" && encoding !== "windows-1251") encoding = "UTF-8";
        var response = JSON.parse(api.ShowForm(JSON.stringify({title:"Настройки", fields:[
            {type:"group", label:"Операции"},
            {type:"multiselect", id:"operations", label:"Выберите операции",
                items:["Исправлять нумерацию примечаний", "Удалять неиспользуемые изображения"],
                "default":["Исправлять нумерацию примечаний"], required:true},
            {type:"checkbox", id:"recursive", label:"Обрабатывать вложенные папки", "default":false},
            {type:"select", id:"encoding", label:"Кодировка сохранения", items:["UTF-8", "windows-1251"],
                "default":encoding},
            {type:"folder", id:"output", label:"Выходная папка", required:true,
                "default":api.GetScriptSetting("output", "D:\Books\Output")},
            {type:"number", id:"limit", label:"Максимум книг", min:1, max:1000, "default":25, required:true},
            {type:"text", id:"suffix", label:"Суффикс результата", "default":"_DONE", required:true}
        ]})));
        if (response.status === "cancelled") return response;
        if (response.status !== "ok") throw new Error("Параметры не получены.");
        var values = response.values;
        if (Math.floor(values.limit) !== values.limit) throw new Error("Максимум книг должен быть целым.");
        if (!/^[a-zA-Z0-9_-]+$/.test(values.suffix)) throw new Error("Неверный суффикс результата.");
        if (!api.DirectoryExists(values.output)) throw new Error("Выберите существующую выходную папку.");
        if (!api.SetScriptSetting("output", values.output) || !api.SetScriptSetting("encoding", values.encoding))
            throw new Error("Не удалось запомнить параметры.");
        return api.ShowTextReport("Выбранные параметры", JSON.stringify(values, null, 2));
    } catch (error) {
        return api.ShowMessage(String(error.message || error), "Настройки", "ok", "error");
    }
}
