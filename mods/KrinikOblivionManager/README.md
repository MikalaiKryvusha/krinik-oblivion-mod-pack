# KrinikOblivionManager

Мод Криника для главного меню Oblivion Remastered. Показывает логотип сборки и нативную кнопку «Отзыв» / Feedback. Кнопка вызывает общий сборщик, используемый лаунчером KOMP. Отчёт и текст отзыва остаются у игрока до отправки.

В комплекте Full лаунчер устанавливает и удаляет мод по своему журналу. Отдельный мод предназначен для установки, в которой уже работает UE4SS 3.0.1. Закройте игру и распакуйте ZIP с сохранением путей в её корень. Файлы окажутся под `OblivionRemastered/Binaries/Win64/ue4ss/Mods/KrinikOblivionManager`. Для ручной установки удаление затрагивает только этот каталог. Если мод установлен лаунчером, используйте его настройки сборки.

The Full installer manages this mod through its installation journal. The separate ZIP requires a working UE4SS 3.0.1 installation. Exit the game and extract it to the game root, preserving paths. For a manual installation, remove only the mod’s own folder. The menu button opens a local feedback window. Collecting logs and saving a ZIP are optional; the player reviews and sends any attachment.

## Сборка из исходников

В корне репозитория выполните `python pack/build-manager.py <новая папка>`. Требуются Windows x64, установленный .NET SDK и сборки .NET Framework 4.x. Скрипт использует компилятор Roslyn из установленного SDK. В результат входят Lua-мод, файл включения, PNG логотипа и небольшой WinForms-сборщик. Тот же исходник сборщика компилируется в однофайловый лаунчер.
