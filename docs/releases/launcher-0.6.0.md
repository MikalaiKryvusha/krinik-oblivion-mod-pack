<p align="center"><a href="https://github.com/MikalaiKryvusha/krinik-oblivion-mod-pack"><img src="https://raw.githubusercontent.com/MikalaiKryvusha/krinik-oblivion-mod-pack/main/art/storefront/komp-cover.webp" width="960" alt="Krinik Oblivion Launcher 0.6.0"></a></p>

<p align="center">
  <a href="https://github.com/MikalaiKryvusha/krinik-oblivion-mod-pack/blob/main/docs/releases/launcher-0.6.0.md#русский"><img src="https://img.shields.io/badge/Русский-C0392B?style=for-the-badge" alt="Русский"></a>
  &nbsp;
  <a href="https://github.com/MikalaiKryvusha/krinik-oblivion-mod-pack/blob/main/docs/releases/launcher-0.6.0.md#english"><img src="https://img.shields.io/badge/English-2C7BE5?style=for-the-badge" alt="English"></a>
</p>

---

## Русский

**Если игра не запустилась, лаунчер поможет запустить её снова.** Чтобы получить новую версию, нажмите «Обновить лаунчер».

<p align="center"><a href="https://github.com/MikalaiKryvusha/krinik-oblivion-mod-pack/releases/download/launcher-v0.6.0/KrinikOblivionLauncher_0.6.0.exe"><img src="https://raw.githubusercontent.com/MikalaiKryvusha/krinik-oblivion-mod-pack/main/art/storefront/download-ru.webp" width="320" alt="Скачать лаунчер 0.6.0"></a></p>

`KrinikOblivionLauncher_0.6.0.exe` · SHA-256 `PENDING`

[Отчёт локальной проверки Защитником Windows](https://github.com/MikalaiKryvusha/krinik-oblivion-mod-pack/blob/launcher-v0.6.0/docs/releases/KrinikOblivionLauncher_0.6.0_Defender.txt)

### Что нового

- **Неудачный запуск больше не мешает следующему.** Если загрузчик OBSE сообщил об ошибке, лаунчер сам закроет его окно и запустит игру заново. Если прошлый запуск завис, лаунчер спросит, подождать ещё или завершить его. Сохранения останутся на месте. Раньше лаунчер отвечал, что игра уже запущена, и зависший процесс приходилось закрывать в диспетчере задач.

  ![Кнопка «Играть» при зависшем запуске: лаунчер спрашивает, подождать или завершить его](https://raw.githubusercontent.com/MikalaiKryvusha/krinik-oblivion-mod-pack/main/docs/releases/media/launcher-0.6.0/question_ru.webp)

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

**If the game does not start, the launcher helps you start it again.** To get the new version, click “Update launcher”.

<p align="center"><a href="https://github.com/MikalaiKryvusha/krinik-oblivion-mod-pack/releases/download/launcher-v0.6.0/KrinikOblivionLauncher_0.6.0.exe"><img src="https://raw.githubusercontent.com/MikalaiKryvusha/krinik-oblivion-mod-pack/main/art/storefront/download-en.webp" width="320" alt="Download Launcher 0.6.0"></a></p>

`KrinikOblivionLauncher_0.6.0.exe` · SHA-256 `PENDING`

[Local Microsoft Defender scan report](https://github.com/MikalaiKryvusha/krinik-oblivion-mod-pack/blob/launcher-v0.6.0/docs/releases/KrinikOblivionLauncher_0.6.0_Defender.txt)

### What’s new

- **A failed start no longer gets in the way of the next one.** If the OBSE loader has reported an error, the launcher closes its window and starts the game again. If the last start hangs, the launcher asks whether to wait or to end it. Your saves stay in place. Until now, the launcher said that the game was already running, and you had to close the stuck process in Task Manager.

  ![The Play button after a start that hangs: the launcher asks whether to wait or to end it](https://raw.githubusercontent.com/MikalaiKryvusha/krinik-oblivion-mod-pack/main/docs/releases/media/launcher-0.6.0/question_en.webp)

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
