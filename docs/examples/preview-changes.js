function Run() {
    var api = window.external;
    var before = 'Глава первая\nМосква - столица России.\nСледующий абзац без изменений.\n"Добрый день!"';
    var after = 'Глава первая\nМосква — столица России.\nСледующий абзац без изменений.\n«Добрый день!»';
    return api.ShowPreview(before, after, '{"title":"Глава первая","collapseUnchanged":false}');
}
