<p align="center"><a href="https://github.com/MikalaiKryvusha/krinik-oblivion-mod-pack"><img src="https://raw.githubusercontent.com/MikalaiKryvusha/krinik-oblivion-mod-pack/main/art/storefront/komp-cover.webp" width="960" alt="Krinik Oblivion Launcher 0.6.0"></a></p>

<p align="center">
  <a href="https://github.com/MikalaiKryvusha/krinik-oblivion-mod-pack/blob/main/docs/releases/launcher-0.6.0.md#русский"><img src="https://img.shields.io/badge/Русский-C0392B?style=for-the-badge" alt="Русский"></a>
  &nbsp;
  <a href="https://github.com/MikalaiKryvusha/krinik-oblivion-mod-pack/blob/main/docs/releases/launcher-0.6.0.md#english"><img src="https://img.shields.io/badge/English-2C7BE5?style=for-the-badge" alt="English"></a>
</p>

---

## Русский

**Лаунчер остаётся открытым, пока запускается игра, и помогает, если она не запустилась.** Чтобы получить новую версию, нажмите «Обновить лаунчер».

<p align="center"><a href="https://github.com/MikalaiKryvusha/krinik-oblivion-mod-pack/releases/download/launcher-v0.6.0/KrinikOblivionLauncher_0.6.0.exe"><img src="https://raw.githubusercontent.com/MikalaiKryvusha/krinik-oblivion-mod-pack/main/art/storefront/download-ru.webp" width="320" alt="Скачать лаунчер 0.6.0"></a></p>

`KrinikOblivionLauncher_0.6.0.exe` · SHA-256 `d81083c0b9c33f13a0dda4a8bd2ff2ceb9ba503fa7c7bb5c0e87bdc994e1baf6`

[Отчёт локальной проверки Защитником Windows](https://github.com/MikalaiKryvusha/krinik-oblivion-mod-pack/blob/launcher-v0.6.0/docs/releases/KrinikOblivionLauncher_0.6.0_Defender.txt)

### Что нового

- **После нажатия «Играть» лаунчер ждёт вместе с вами.** Он закроется сам, когда появится окно игры. Если вы передумали, нажмите «Отмена». Пока игра запускается, лаунчер показывает, чем сейчас занят Сиродил: для этого написаны триста строк, при каждом запуске выбирается одна из них.

  ![Кнопка «Играть»: лаунчер показывает, что игра запускается, и закрывается, когда появляется её окно](https://raw.githubusercontent.com/MikalaiKryvusha/krinik-oblivion-mod-pack/main/docs/releases/media/launcher-0.6.0/start_ru.webp)

- **Если игра не запустилась, лаунчер сообщит об этом.** Он откроет окно «Игра не запустилась», где можно запустить игру ещё раз или отправить отзыв. Если причину назвал загрузчик OBSE, лаунчер покажет его слова. Раньше после неудачного запуска лаунчер отвечал, что игра уже запущена, и зависший процесс приходилось закрывать в диспетчере задач. Сохранения остаются на месте.

  ![Окно «Игра не запустилась» с кнопками «Запустить снова», «Отзыв» и «Закрыть»](https://raw.githubusercontent.com/MikalaiKryvusha/krinik-oblivion-mod-pack/main/docs/releases/media/launcher-0.6.0/failed_ru.webp)

<!-- no picture: nothing new to see, the button works where it refused before -->
- **Игра, запущенная из другой папки, больше не мешает.** Лаунчер проверяет только ту копию игры, с которой работает.
<!-- no picture: a switch of a start cannot be seen, its effect comes with pack 0.5.0 -->
- **Сборка сама сообщает лаунчеру, с какими параметрами запускать игру.** Первой это использует сборка 0.5.0: в полной редакции загрузчик OBSE будет ждать, пока загрузятся все моды, даже если им нужно больше минуты. Сборка 0.4.6 запускается как прежде.
<!-- no picture: files inside an archive -->
- **В архив отзыва попадают отчёты о падениях игры за последнюю неделю.** По ним легче найти причину. Отчёты пишут моды Oblivion Performance Fix и Mainspring, лаунчер убирает из них имя пользователя и пути к папкам.
<!-- no picture: the screen is the same as before, only the way back now goes through -->
- **Прерванную установку можно отменить, даже если часть файлов изменилась или пропала.** Нажмите «Восстановить», затем откройте «Настройки сборки» и нажмите «Проверить»: лаунчер вернёт недостающие файлы сборки.
<!-- no picture: a change in the amount of reading -->
- **Лаунчер читает с диска меньше данных.** При установке и обновлении полной сборки примерно в три раза, при удалении примерно в пять раз.
<!-- no picture: one more line in a known message -->
- **Если «Проверить» не может восстановить файл, лаунчер называет этот файл и подсказывает, что делать.**

[Как установить и восстановить сборку](https://github.com/MikalaiKryvusha/krinik-oblivion-mod-pack/blob/main/README.md#как-установить) · [Руководство по сборке 0.4.6 в PDF](https://github.com/MikalaiKryvusha/krinik-oblivion-mod-pack/blob/main/docs/guide/Krinik_Oblivion_Mod_Pack_0.4.6_guide.pdf)

---

## English

**The launcher stays open while the game starts, and helps if it does not.** To get the new version, click “Update launcher”.

<p align="center"><a href="https://github.com/MikalaiKryvusha/krinik-oblivion-mod-pack/releases/download/launcher-v0.6.0/KrinikOblivionLauncher_0.6.0.exe"><img src="https://raw.githubusercontent.com/MikalaiKryvusha/krinik-oblivion-mod-pack/main/art/storefront/download-en.webp" width="320" alt="Download Launcher 0.6.0"></a></p>

`KrinikOblivionLauncher_0.6.0.exe` · SHA-256 `d81083c0b9c33f13a0dda4a8bd2ff2ceb9ba503fa7c7bb5c0e87bdc994e1baf6`

[Local Microsoft Defender scan report](https://github.com/MikalaiKryvusha/krinik-oblivion-mod-pack/blob/launcher-v0.6.0/docs/releases/KrinikOblivionLauncher_0.6.0_Defender.txt)

### What’s new

- **After you click “Play”, the launcher waits with you.** It closes by itself when the game window appears. If you change your mind, click “Cancel”. While the game starts, the launcher shows what Cyrodiil is up to: there are three hundred lines, and each start picks one of them.

  ![The Play button: the launcher shows that the game is starting and closes when its window appears](https://raw.githubusercontent.com/MikalaiKryvusha/krinik-oblivion-mod-pack/main/docs/releases/media/launcher-0.6.0/start_en.webp)

- **If the game does not start, the launcher tells you.** You can start it again or send feedback right there. If the OBSE loader has named the reason, the launcher shows its words. Until now, after a failed start the launcher said that the game was already running, and you had to close the stuck process in Task Manager. Your saves stay in place.

  ![The window “The game did not start” with the buttons “Start again”, “Feedback” and “Close”](https://raw.githubusercontent.com/MikalaiKryvusha/krinik-oblivion-mod-pack/main/docs/releases/media/launcher-0.6.0/failed_en.webp)

<!-- no picture: nothing new to see, the button works where it refused before -->
- **A game started from another folder no longer gets in the way.** The launcher checks only the copy of the game it works with.
<!-- no picture: a switch of a start cannot be seen, its effect comes with pack 0.5.0 -->
- **The mod pack itself tells the launcher how to start the game.** Mod pack 0.5.0 will be the first to use this: in the Full edition, the OBSE loader will wait until all mods are loaded, even if they need more than a minute. Mod pack 0.4.6 starts the way it did before.
<!-- no picture: files inside an archive -->
- **The feedback archive includes the game’s crash reports from the past week.** They make the cause easier to find. The reports are written by Oblivion Performance Fix and Mainspring, and the launcher removes your user name and folder paths from them.
<!-- no picture: the screen is the same as before, only the way back now goes through -->
- **You can undo an interrupted installation even if some files have changed or disappeared.** Click “Restore”, then open “Mod pack settings” and click “Verify”: the launcher brings back the missing files of the pack.
<!-- no picture: a change in the amount of reading -->
- **The launcher reads less data from the disk.** About three times less when it installs or updates the Full edition, and about five times less when it removes it.
<!-- no picture: one more line in a known message -->
- **If “Verify” cannot repair a file, the launcher names the file and tells you what to do.**

[Install and repair the mod pack](https://github.com/MikalaiKryvusha/krinik-oblivion-mod-pack/blob/main/README.md#install-and-play) · [PDF guide for mod pack 0.4.6](https://github.com/MikalaiKryvusha/krinik-oblivion-mod-pack/blob/main/docs/guide/Krinik_Oblivion_Mod_Pack_0.4.6_guide.pdf)
