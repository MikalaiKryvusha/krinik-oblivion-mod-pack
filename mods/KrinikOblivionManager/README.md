# KrinikOblivionManager

Мод Криника для главного меню Oblivion Remastered. Логотип сборки появляется рядом с логотипом игры уже на экране «Нажмите любую кнопку». Номер сборки и кнопка «Отзыв» плавно проявляются вместе с кнопками меню после нажатия. В подменю, включая «Моды», панель плавно скрывается вместе с логотипом игры. Под окном подтверждения она остаётся затемнённой. На заставке и во вступительном ролике её нет. Кнопка открывает то же окно, что и лаунчер KOMP. Отчёт и текст отзыва остаются у игрока до отправки.

В комплекте Full лаунчер устанавливает и удаляет мод по своему журналу. Для отдельной установки нужен работающий UE4SS. Закройте игру и распакуйте ZIP с сохранением путей в её корень. Файлы окажутся под `OblivionRemastered/Binaries/Win64/ue4ss/Mods/KrinikOblivionManager`. Файл `version.png` содержит номер конкретного выпуска. Для ручной установки удаление затрагивает только этот каталог. Если мод установлен лаунчером, используйте его настройки сборки.

The Full installer manages this mod through its installation journal. The separate ZIP needs a working UE4SS installation. Exit the game and extract the ZIP to the game root, preserving paths. The logo appears beside the game's logo on the "Press any key" screen. The pack version and the Feedback button fade in with the menu buttons after the key press. The group follows the game's submenu fades. Keep the matching version.png with each release. For a manual installation, remove only the mod’s own folder. The menu button opens a local feedback window. Collecting logs and saving a ZIP are optional. The player reviews and sends any attachment.

## Сборка из исходников

В корне репозитория выполните `python pack/build-manager.py <новая папка>`. Требуются Windows x64, установленный .NET SDK и сборки .NET Framework 4.x. Скрипт использует компилятор Roslyn из установленного SDK. В результат входят Lua-мод, файл включения, PNG логотипа и небольшой WinForms-сборщик. Тот же исходник сборщика компилируется в однофайловый лаунчер.
