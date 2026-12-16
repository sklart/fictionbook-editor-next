# Контекст для пилотной локализации

Снимок источников — e6c5e8be5575bb7980d61c00ac0f48bc8ad15d03. Ключи и привязки взяты из [key-map](../../localization/weblate/key-map.json), значения — из соответствующих файлов компонентов. Черновики предназначены для согласования с рецензентами. В Weblate переносится только одобренное значение. В Explanation достаточно добавить назначение и ограничение из последней колонки.

| Компонент | Ключ | Английский оригинал | Текущий перевод | Предлагаемый перевод | Обоснование и контекст |
|---|---|---|---|---|---|
| Editor (uk-UA) | [`fbv.error.com_format`](https://hosted.weblate.org/translate/fictionbook-editor-next/editor/uk/?checksum=599f34a2af1781fc) | COM Error: %x [%s] | COM Error: %x [%s] | Помилка COM: %x [%s] | Ошибка COM в валидаторе FBV. В украинском пакете оставался английский текст. Сохранить %x, %s и порядок. |
| Editor (uk-UA) | [`fbe.menu.idr_mainframe.edit.remove_outer_section`](https://hosted.weblate.org/translate/fictionbook-editor-next/editor/uk/?checksum=a17c0ddd91902ae4) | Remove &outer section | За&брати зовнішній | При&брати зовнішній розділ | Меню «Редактирование». Команда удаляет внешний раздел. Сохранить одну мнемонику и сверить её с соседями. |
| Editor (uk-UA) | [`fbe.replace.preview.message`](https://hosted.weblate.org/translate/fictionbook-editor-next/editor/uk/?checksum=bfe03e76d439689a) | Number of replacements: %Iu. Continue? | Кількість замін: %Iu. Продовжити? | Кількість замін: %Iu. Продовжити заміну? | Подтверждение «Заменить всё». %Iu подставляет количество замен и должно остаться без изменений. |
| Editor (uk-UA) | [`fbe.document.new_history`](https://hosted.weblate.org/translate/fictionbook-editor-next/editor/uk/?checksum=469b9ab829a5907a) | 1.0 — document created | 1.0 — створення документа | 1.0 — документ створено | Первая запись истории нового FB2. Сохранить номер версии истории и тире. |
| Plugins (uk-UA) | [`export_html.runtime.error_open_file`](https://hosted.weblate.org/translate/fictionbook-editor-next/plugins/uk/?checksum=f523a3379d4f6370) | Can't open %s: %s | Не вдалося відкрити %s: %s | Не вдалося відкрити «%s»: %s | Ошибка ExportHTML. Первый %s — путь, второй — пояснение ошибки. Порядок параметров фиксирован. |
| Plugins (uk-UA) | [`export_docx.runtime.save_file_filter`](https://hosted.weblate.org/translate/fictionbook-editor-next/plugins/uk/?checksum=a0f2477b24bc0005) | Word document (*.docx)\|*.docx\| | Документ Word (*.docx)\|*.docx\| | Документ Word у форматі DOCX (*.docx)\|*.docx\| | Фильтр диалога сохранения. Можно изменить подпись. Маску, разделители и расширение сохранить. |
| Installer (bg-BG) | [`nsis.DeploymentModeTitle`](https://hosted.weblate.org/translate/fictionbook-editor-next/installer/bg/?checksum=85f1bcf9f1458614) | Deployment type | Отсутствует. Runtime использует Deployment type | Начин на разполагане | Заголовок выбора между установкой и переносимой копией. Проверить формулировку с рецензентом болгарского. |

В первую публикацию включите английский остаток COM и обрезанную подпись меню. Остальные строки можно добавить после подтверждения рецензентом.

В начальном глоссарии Source означает «Код» в режиме редактирования. В контексте происхождения данных используйте «источник» или «джерело». При необходимости рецензент добавит второй вариант с пояснением.
