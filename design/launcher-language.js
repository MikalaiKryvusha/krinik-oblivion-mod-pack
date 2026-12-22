(() => {
  const panel = document.querySelector('.stronghold .window-controls');
  if (!panel) return;
  const original = panel.querySelector('.window-language');
  const picker = document.createElement('div');
  picker.className = 'language-picker';
  original.replaceWith(picker);
  picker.innerHTML = '<button type="button" class="window-control window-language" aria-haspopup="menu" aria-expanded="false"><span></span><i class="window-icon icon-chevron"></i></button><div class="language-options" role="menu" hidden><button type="button" role="menuitemradio" lang="ru">Русский</button><button type="button" role="menuitemradio" lang="en">English</button></div>';
  const toggle = picker.firstElementChild;
  const menu = picker.lastElementChild;
  const choices = [...menu.children];
  const savedLanguage = new URLSearchParams(location.search).get('ui') || localStorage.getItem('komp.interfaceLanguage');
  let language = ['ru', 'en'].includes(savedLanguage) ? savedLanguage : (navigator.language.toLowerCase().startsWith('ru') ? 'ru' : 'en');
  const labels = new Map(Object.entries({
    'Требуется обновление лаунчера':'Launcher update required',
    'Что нового':'What’s new', 'Язык текста':'Text language', 'Руководство':'Guide',
    'Новая версия сборки':'New mod pack version', 'Новая версия лаунчера':'New launcher version',
    'Английская (оригинал)':'English (original)', 'Русская (SynthVoiceRu)':'Russian (SynthVoiceRu)',
    'Версия игры: 1.512.105.0 · билд 237883':'Game version: 1.512.105.0 · build 237883',
    'Лаунчер':'Launcher','Установить сборку':'Install mod pack','О сборке':'About','Отзыв':'Feedback','Играть':'Play',
    'Сборка ещё не опубликована.':'The mod pack has not been published yet.','Проверяем выпуски KOMP…':'Checking KOMP releases…',
    'Для этой версии игры пока нет выпуска.':'No release is available for this game version.','Для этого выпуска нужны файлы Deluxe.':'This release requires the Deluxe files.',
    'Не удалось проверить обновления. Проверьте подключение к интернету.':'Could not check for updates. Check your internet connection.',
    'Файлы выпуска не удалось проверить.':'Release verification failed.','Проверить ещё раз':'Try again',
    'Обновить сборку':'Update mod pack','Обновить лаунчер':'Update launcher','Скачать сборку':'Download mod pack',
    'Приостановить':'Pause','Скачиваем файлы сборки':'Downloading mod pack files','Продолжить загрузку':'Resume download',
    'Скачанная часть сохранена.':'Your download progress was saved.','Загрузка остановлена':'Download paused','Сборка скачана':'Mod pack downloaded',
    'Выберите папку с игрой':'Select your game folder','Ищем Oblivion Remastered':'Looking for Oblivion Remastered',
    'Проверяем папку игры':'Checking game folder','В этой папке игра не найдена':'Game not found in this folder',
    'Билд игры отсутствует в каталоге':'Unsupported game build','Игра найдена':'Game found',
    'Состояние установки требует проверки':'Installation needs checking','Установка была прервана':'Installation interrupted',
    'Сборка установлена':'Mod pack installed','Сборка установлена.':'Mod pack installed.','Настройки сборки':'Mod pack settings',
    'Установка сборки':'Install mod pack','Восстановить сборку':'Repair installation','Сменить папку':'Change folder',
    'Выбрать папку':'Select folder','Папка игры':'Game folder','Обзор…':'Browse…','Выберите копию игры':'Select a game installation',
    'Исправленная ваниль':'Fixed Vanilla','Полная сборка Krinik Oblivion Mod Pack':'Full Krinik Oblivion Mod Pack',
    'Исправляет ошибки игры и дополнений, сохраняя привычный игровой процесс.':'Fixes bugs in the game and its expansions while keeping the original gameplay.',
    'Меняет игровой процесс, делает игру удобнее и даёт больше поводов исследовать живой мир Сиродила.':'Expands gameplay and gives you more freedom to explore Cyrodiil.',
    'Язык сборки':'Mod pack language','Английский':'English','Русский':'Russian','Озвучка':'Voices','Применить':'Apply',
    'Николай Кривуша':'Mikalai Kryvusha','Автор Krinik Oblivion Mod Pack':'Creator of Krinik Oblivion Mod Pack','Почта':'Email',
    'Репозиторий проекта':'Project repository','GitHub автора':'Creator on GitHub','Закрыть':'Close','Закрыть окно':'Close window','Свернуть':'Minimise',
    'Удалить сборку':'Uninstall mod pack','Установлена прежняя версия сборки':'An earlier version of the mod pack is installed',
    'Да':'Yes','Нет':'No',    'Удалить сборку Krinik Oblivion Mod Pack и вернуть игру в тот вид, в каком она была до установки сборки? Сохранения останутся на месте. Закройте игру перед удалением.':
      'Uninstall Krinik Oblivion Mod Pack and return the game to the state it had before the mod pack was installed? Your saves stay in place. Close the game before uninstalling.',
    'Перейти на исправленную ваниль? Моды полной сборки будут удалены, сохранения останутся на месте. Закройте игру перед изменением.':
      'Switch to Fixed Vanilla? The mods of the full pack will be removed and your saves stay in place. Close the game before the change.',
    'Лаунчер не может продолжить: эти файлы игры изменены вне лаунчера. Верните их или проверьте целостность игры в Steam.':
      'The launcher cannot continue: these game files were changed outside the launcher. Restore them or verify the game files in Steam.','Состояние после удаления':'After uninstalling','Чистая игра':'Unmodified game',
    'Рассчитать план':'Review changes','Удаление сборки':'Uninstall mod pack','План изменений':'Planned changes','Применить изменения':'Apply changes',
    'Сохранить':'Keep','Добавить':'Add','Заменить':'Replace','Вернуть исходный файл':'Restore original','Удалить':'Remove','Конфликт':'Conflict',
    'Подготовить перевод':'Prepare translation','Есть конфликты. Сначала проверьте перечисленные файлы.':'Resolve the listed file conflicts first.',
    'Если архива ещё нет, скачайте его у автора и выберите файл на компьютере.':'Download the archive from its creator and select the file on your computer.',
    'Выбрать архив':'Select archive','Архив проверен':'Archive verified','Подготовка':'Preparing','Проверяем файлы…':'Checking files…',
    'Готовим файлы сборки…':'Preparing mod pack files…','Проверяем файлы установки…':'Checking installation files…','Готово':'Done',
    'Устанавливаем исправленную ваниль':'Installing Fixed Vanilla','Устанавливаем полную сборку':'Installing Full','Восстанавливаем игру':'Restoring game',
    'Сборка удалена. Исходные файлы восстановлены.':'Mod pack removed. Original files restored.',
    'Восстановлено состояние до прерванной операции.':'The previous installation was restored.',
    'Выберите русский текст в настройках игры.':'Select Russian text in the game settings.',
    'Проверьте, что в настройках игры выбран английский текст.':'Select English text in the game settings.',
    'Проверка установки':'Installation check','Обновляем лаунчер':'Updating launcher','Вариант сборки':'Mod pack edition','Выбор сборки':'Choose an edition',
    'Установка и действия со сборкой':'Installation and mod pack actions','Русский текст':'Russian text','Английский текст':'English text'
  }));
  function translated(value) {
    const text = value.trim();
    let result = labels.get(text);
    if (!result) {
      const prefix = [
        ['Папка игры: ', 'Game folder: '], ['Версия каталога ', 'Catalog version '],
        ['Доступна новая версия сборки ', 'Mod pack update available: '], ['Доступна новая версия лаунчера ', 'Launcher update available: '],
        ['Доступно обновление состава ', 'Mod pack update available: '], ['Порядок плагинов: ', 'Plugin order: '],
        ['Сторонние плагины: ', 'Additional plugins: '], ['Озвучка: ', 'Voices: ']
      ].find(([ru]) => text.startsWith(ru));
      if (prefix) result = prefix[1] + text.slice(prefix[0].length);
      else if (text.includes(' · ')) result = text.split(' · ').map(x => labels.get(x) || x.replace(/^билд /,'build ').replace(/^каталог /,'catalog ').replace(/^Версия /,'Version ')).join(' · ');
      else result = text.replace(/^Файлы выпуска (.+) проверены\.$/,'Release $1 verified.').replace(/^Данные сборки: (\d+) байт\.$/,'Download size: $1 bytes.');
      result = result.replace(/ МБ/g,' MB').replace(/ из /g,' of ').replace(/прошло /g,'elapsed ').replace(/осталось /g,'remaining ').replace(/MB\/с/g,'MB/s');
    }
    return value.replace(text,result);
  }
  const originals = new WeakMap();
  function renderNode(node) {
    if (node.nodeType === Node.ELEMENT_NODE) {
      if (picker.contains(node)) return;
      for (const attr of ['aria-label','title']) if (node.hasAttribute(attr)) renderNode(node.getAttributeNode(attr));
      for (const child of node.childNodes) renderNode(child);
      return;
    }
    if (![Node.TEXT_NODE,Node.ATTRIBUTE_NODE].includes(node.nodeType)) return;
    const value = node.nodeValue;
    let record = originals.get(node);
    if (!record || record.output !== value) record = { source:value };
    record.output = language === 'en' ? translated(record.source) : record.source;
    originals.set(node,record);
    if (value !== record.output) node.nodeValue = record.output;
  }
  function close(focus = false) {
    menu.hidden = true;
    toggle.setAttribute('aria-expanded','false');
    if (focus) toggle.focus();
  }
  function render() {
    document.documentElement.lang = language;
    toggle.firstElementChild.textContent = language.toUpperCase();
    toggle.setAttribute('aria-label',language === 'en' ? 'Interface language' : 'Язык интерфейса');
    choices.forEach(button => button.setAttribute('aria-checked', String(button.lang === language)));
    const root = panel.closest('.stronghold');
    const heading = language === 'ru' ? 'Русский' : 'English';
    for (const link of root.querySelectorAll('a.release-notes')) {
      const url = new URL('https://github.com/MikalaiKryvusha/krinik-oblivion-mod-pack/releases/tag/' + link.dataset.tag);
      url.hash = heading.toLowerCase() + ':~:text=' + heading;
      link.href = url.href;
      const pack = link.dataset.tag.startsWith('v');
      const product = language === 'ru' ? (pack ? 'сборке' : 'лаунчере') : (pack ? 'the mod pack' : 'the launcher');
      const version = link.closest('li').querySelector('strong').textContent;
      link.setAttribute('aria-label', (language === 'ru' ? 'Что нового в ' : 'What’s new in ') + product + ' ' + version);
    }
    renderNode(root);
    renderNode(document.querySelector('#details'));
  }
  toggle.addEventListener('click',() => {
    if (!menu.hidden) { close(true); return; }
    menu.hidden = false;
    toggle.setAttribute('aria-expanded','true');
    choices.find(button => button.lang === language).focus();
  });
  choices.forEach(button => button.onclick = () => {
    language = button.lang;
    localStorage.setItem('komp.interfaceLanguage',language);
    render(); close(true);
  });
  picker.addEventListener('keydown', event => {
    if (event.key === 'Escape') { event.preventDefault(); close(true); }
    if (['ArrowDown','ArrowUp'].includes(event.key)) {
      event.preventDefault();
      if (menu.hidden) toggle.click();
      else choices[(choices.indexOf(document.activeElement)+1)%choices.length].focus();
    }
  });
  document.addEventListener('pointerdown', e => { if (!picker.contains(e.target)) close(); });
  picker.addEventListener('focusout', e => { if (!picker.contains(e.relatedTarget)) close(); });
  window.addEventListener('blur',() => close());
  const observer = new MutationObserver(records => {
    for (const record of records) {
      if (picker.contains(record.target)) continue;
      if (record.type === 'childList') for (const node of record.addedNodes) renderNode(node);
      else if (record.type === 'attributes') {
        const node = record.target.getAttributeNode(record.attributeName);
        if (node) renderNode(node);
      } else renderNode(record.target);
    }
  });
  for (const root of [panel.closest('.stronghold'),document.querySelector('#details')])
    observer.observe(root,{childList:true,subtree:true,characterData:true,attributes:true,attributeFilter:['aria-label','title']});
  render();
})();
