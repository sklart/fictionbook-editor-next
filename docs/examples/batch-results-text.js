function Run() {
    var report = [
        "Найдено книг: 25", "Успешно обработано: 23", "Пропущено: 1", "Ошибок: 1", "",
        "Книга 17.fb2 — ошибка валидации XML."
    ].join("\r\n");
    return window.external.ShowTextReport("Результаты пакетной обработки", report);
}
