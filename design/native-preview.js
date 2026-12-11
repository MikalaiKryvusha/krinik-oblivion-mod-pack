// The same Ivory page runs as a design preview and in the Windows launcher.
(() => {
  const bridge = window.chrome?.webview;
  const screen = document.querySelector('[data-screen="stronghold"]');
  if (!bridge || location.origin !== 'https://komp.test' || !screen) return;

  const send = (action, data = {}) => bridge.postMessage({ action, ...data });
  const statusText = screen.querySelector('.install-status strong');
  const status = screen.querySelector('.install-status');
  const primary = screen.querySelector('[data-action="install"]');
  const folder = screen.querySelector('[data-action="folder"]');
  const version = document.createElement('span');
  version.className = 'native-version';
  const gameInfo = status.querySelector('.detected-game');
  gameInfo.querySelectorAll('small').forEach(item => item.remove());
  const rootText = document.createElement('small');
  gameInfo.append(version, rootText);
  const remove = document.createElement('button');
  remove.className = 'plate build-settings';
  remove.type = 'button';
  remove.dataset.action = 'native-remove';
  remove.textContent = 'Удалить сборку';
  primary.before(remove);
  const play = document.createElement('button');
  play.className = 'plate primary';
  play.type = 'button';
  play.dataset.action = 'native-play';
  play.textContent = 'Играть';
  primary.after(play);
  let game = { status: 'unselected' };
  let canApply = false;
  let canAcquire = false;
  let inspectPlans = false;
  let canPlay = false;
  let available = [];
  let reopenSetup = false;
  const notices = document.createElement('ul');
  notices.className = 'update-notices update-list';
  notices.setAttribute('aria-live', 'polite');
  notices.hidden = true;
  screen.querySelector('.stronghold-heading').append(notices);
  const feedLabels = {
    checking: 'Проверяем выпуски KOMP…',
    empty: 'Сборка ещё не опубликована.',
    unsupported: 'Для этой версии игры пока нет выпуска.',
    'deluxe-missing': 'Для этого выпуска нужны файлы Deluxe.',
    offline: 'Не удалось проверить обновления. Проверьте подключение к интернету.',
    invalid: 'Файлы выпуска не удалось проверить.',
  };
  function showFeed(data) {
    if ((game.root ?? null) !== data.root || ['checking', 'searching'].includes(game.status)) return;
    notices.replaceChildren();
    notices.dataset.feed = data.status;
    if (game.status === 'catalog-missing') {
      const incompatible = data.status === 'deluxe-missing' || data.status === 'unsupported';
      primary.disabled = incompatible;
      folder.hidden = !incompatible;
    }
    function notice(text, action, onclick) {
      const card = document.createElement('li');
      const line = document.createElement('p');
      line.textContent = text;
      card.append(line);
      if (action) {
        const button = document.createElement('button');
        button.className = 'plate';
        button.textContent = action;
        button.onclick = onclick;
        card.append(button);
      }
      notices.append(card);
    }
    if (data.availableVersion) {
      notice(`Доступна новая версия сборки ${data.availableVersion}`, game.installed ? 'Обновить сборку' :
        inspectPlans && 'Скачать сборку', () => send('get-pack'));
    } else if (data.downloadedVersion) {
      notice(data.localRevision ? `Доступно обновление состава ${data.downloadedVersion}` :
        `Доступна новая версия сборки ${data.downloadedVersion}`, 'Обновить сборку', () => send('update-pack'));
    } else if (feedLabels[data.status]) {
      const retry = ['offline', 'invalid'].includes(data.status);
      notice(feedLabels[data.status], retry && 'Проверить ещё раз', () => send('retry-feed'));
    }
    if (data.launcher) notice(`Доступна новая версия лаунчера ${data.launcher}`, 'Обновить лаунчер', () => send('update-launcher'));
    notices.hidden = !notices.childElementCount;
  }

  const formatBytes = n => new Intl.NumberFormat('ru', { maximumFractionDigits: 1 }).format(n / 1048576) + ' МБ';
  let transferring = false;
  const transferPause = document.createElement('button');
  transferPause.textContent = 'Приостановить';
  transferPause.className = 'text-action';
  transferPause.hidden = true;
  transferPause.onclick = () => send('cancel-download');
  screen.querySelector('.task-progress').append(transferPause);
  window.addEventListener('keydown', event => {
    if (transferring && event.key === 'Escape') send('cancel-download');
  });
  function showTransfer(value, pausable = true, title = 'Скачиваем файлы сборки') {
    transferring = pausable;
    transferPause.hidden = !pausable;
    if (dialog.open) dialog.close();
    const remaining = value.bytesPerSecond > 0 ? Math.ceil((value.total - value.done) / value.bytesPerSecond) : null;
    const time = seconds => Math.floor(seconds/60) + ':' + String(Math.floor(seconds%60)).padStart(2,'0');
    const detail = formatBytes(value.done) + ' из ' + formatBytes(value.total) +
      (remaining === null ? '' : ' · ' + formatBytes(value.bytesPerSecond) + '/с') +
      ' · прошло ' + time(value.elapsed) + (remaining === null ? '' : ' · осталось ' + time(remaining));
    showTaskProgress(screen, title, value.done * 100 / value.total, detail);
  }
  function stopProgress() {
    transferring = false;
    transferPause.hidden = true;
    showTaskProgress(screen, null);
  }
  const gameLabels = {
    unselected: 'Выберите папку с игрой',
    searching: 'Ищем Oblivion Remastered',
    checking: 'Проверяем папку игры',
    invalid: 'В этой папке игра не найдена',
    unsupported: 'Билд игры отсутствует в каталоге',
    'catalog-missing': 'Игра найдена',
    incomplete: 'Состояние установки требует проверки',
    interrupted: 'Установка была прервана',
    ready: 'Игра найдена',
    installed: 'Сборка установлена',
  };
  const actionLabels = {
    keep: 'Сохранить', write: 'Добавить', replace: 'Заменить',
    restore: 'Вернуть исходный файл', remove: 'Удалить', conflict: 'Конфликт', prepare: 'Подготовить перевод',
  };

  document.body.classList.add('native-shell');
  screen.classList.add('native-preview');
  const windowControls = screen.querySelector('.window-controls');
  windowControls.removeAttribute('aria-hidden');
  const chrome = windowControls.querySelectorAll('.window-control');
  for (const [index, action, label] of [[1, 'minimize', 'Свернуть'], [2, 'close', 'Закрыть окно']]) {
    const control = chrome[index];
    const button = document.createElement('button');
    button.type = 'button';
    button.className = control.className;
    button.setAttribute('aria-label', label);
    button.replaceChildren(...control.childNodes);
    button.addEventListener('click', () => send(action));
    control.replaceWith(button);
  }

  function showGame(next) {
    game = next;
    if (['checking', 'searching'].includes(next.status)) notices.hidden = true;
    screen.dataset.nativeStatus = game.status;
    status.hidden = game.status === 'installed';
    statusText.textContent = ['ready', 'catalog-missing'].includes(game.status) ? 'Oblivion Remastered' : gameLabels[game.status];
    version.textContent = game.version ? `Версия ${game.version} · билд ${game.build}` : '';
    version.hidden = !game.version;
    rootText.textContent = game.root ? 'Папка игры: ' + game.root : '';
    rootText.hidden = !game.root;
    if (game.root) status.title = game.root;
    else status.removeAttribute('title');
    folder.textContent = game.root ? 'Сменить папку' : 'Выбрать папку';
    folder.hidden = ['ready','catalog-missing','installed'].includes(game.status);
    folder.disabled = game.status === 'searching' || game.status === 'checking';
    primary.classList.toggle('primary', !canPlay || game.status !== 'installed');
    primary.classList.toggle('build-settings', canPlay && game.status === 'installed');
    primary.disabled = !['ready','installed','catalog-missing'].includes(game.status) &&
      !(canApply && game.status === 'interrupted');
    primary.textContent = game.status === 'installed' ? 'Настройки сборки' : 'Установить сборку';
    if (game.status === 'interrupted') primary.textContent = 'Восстановить сборку';
    remove.hidden = true;
    play.hidden = !canPlay || game.status !== 'installed';
  }

  function chooseFromSetup() {
    reopenSetup = true;
    dialog.close();
    showGame({ ...game, status: 'checking' });
    send('choose-folder');
  }

  function openSetup(prepared = false) {
    if (!prepared && !game.installed && canAcquire && !inspectPlans && notices.dataset.feed === 'available') {
      if (dialog.open) dialog.close();
      send('get-pack', {setup:true});
      return;
    }
    if (game.installed) Object.assign(preference.get(screen), { pack: game.installed.profile, language: game.installed.language });
    if (!available.length || game.status === 'catalog-missing') {
      const label = document.createElement('label');
      label.className = 'game-folder-label';
      label.textContent = 'Папка игры';
      const field = document.createElement('input');
      field.value = game.root ?? '';
      field.readOnly = true;
      const browse = document.createElement('button');
      browse.textContent = 'Обзор…';
      browse.className = 'folder-browse';
      browse.onclick = chooseFromSetup;
      const row = document.createElement('span');
      row.className = 'game-folder-field';
      row.append(field, browse);
      label.append(row);
      dialogBody.replaceChildren(label);
      if (notices.dataset.feed === 'available') {
        const get = document.createElement('button');
        get.className = 'plate primary';
        get.textContent = 'Скачать сборку';
        get.onclick = () => { dialog.close(); send('get-pack'); };
        dialogBody.append(get);
      }
      openDialog('Установка сборки', 'install');
      return;
    }
    showSetup(screen, !game.installed, selection =>
      send('plan', { intent:'install', target:selection.pack, language:selection.language }), available,
      { root:game.root, choose:chooseFromSetup });
    if (game.installed) {
      const uninstall = remove.cloneNode(true);
      uninstall.hidden = false;
      uninstall.onclick = () => { dialog.close(); showRemoval(); };
      dialogBody.append(uninstall);
    }
  }

  function showCopies(copies) {
    const list = document.createElement('div');
    list.className = 'native-copies';
    for (const [index, root] of copies.entries()) {
      const option = document.createElement('button');
      option.type = 'button';
      option.textContent = root;
      option.addEventListener('click', () => {
        dialog.close();
        showGame({ ...game, status: 'checking' });
        send('choose-copy', { index });
      });
      list.append(option);
    }
    dialogBody.replaceChildren(list);
    openDialog('Выберите копию игры');
  }

  function showRemoval() {
    const form = document.createElement('form');
    form.className = 'dialog-form';
    form.innerHTML = `
      <label class="native-label">Состояние после удаления
        <select name="target">
          ${game.installed.profile === 'full' && available.some(p => p.id === 'fixed' && p.language === game.installed.language)
            ? '<option value="fixed">Исправленная ваниль</option>' : ''}
          <option value="clean">Чистая игра</option>
        </select>
      </label>
      <button class="plate primary" type="submit">Рассчитать план</button>`;
    form.addEventListener('submit', event => {
      event.preventDefault();
      const target = form.elements.target.value;
      dialog.close();
      send('plan', { intent: 'remove', target, language: game.installed.language });
    });
    dialogBody.replaceChildren(form);
    openDialog('Удаление сборки', 'install');
  }

  function showPlan(plan) {
    const headline = document.createElement('p');
    headline.textContent = `${plan.target === 'clean' ? 'Чистая игра' : profiles[plan.target].name} · билд ${plan.gameBuild} · каталог ${plan.release}`;
    const detail = document.createElement('p');
    detail.textContent = plan.applicable ? `Данные сборки: ${plan.downloadBytes} байт.`
      : 'Есть конфликты. Сначала проверьте перечисленные файлы.';
    const operations = document.createElement('ul');
    operations.className = 'native-operations';
    for (const operation of plan.operations) {
      const item = document.createElement('li');
      item.dataset.operation = operation.kind;
      item.textContent = `${actionLabels[operation.kind]} · ${operation.path}`;
      if (operation.source || operation.reason) {
        const note = document.createElement('small');
        note.textContent = operation.reason ?? operation.source;
        item.append(note);
      }
      operations.append(item);
    }
    const plugins = document.createElement('p');
    plugins.textContent = `Порядок плагинов: ${plan.plugins.join(', ')}.`;
    dialogBody.replaceChildren(headline, detail, operations, plugins);
    const authorDownloads = Object.entries(plan.archives).filter(([, archive]) => !archive.bundled);
    if (authorDownloads.length) {
      const instruction = document.createElement('p');
      instruction.textContent = 'Если архива ещё нет, скачайте его у автора и выберите файл на компьютере.';
      const archives = document.createElement('ul');
      for (const [file, archive] of authorDownloads) {
        const row = document.createElement('li');
        const link = document.createElement('a');
        link.textContent = archive.title;
        link.href = archive.url;
        link.target = '_blank';
        link.rel = 'noopener noreferrer';
        row.append(link, ` · ${file} `);
        if (canApply && plan.applicable) {
          const pick = document.createElement('button');
          pick.type = 'button';
          pick.dataset.archive = file;
          pick.textContent = 'Выбрать архив';
          pick.onclick = () => send('import-archive', { name: file });
          row.append(pick);
        }
        archives.append(row);
      }
      dialogBody.append(instruction, archives);
    }
    if (plan.language === 'ru') {
      const voice = document.createElement('p');
      voice.textContent = plan.voice === 'original'
        ? 'Оригинальная озвучка.'
        : `Озвучка · ${plan.voice}`;
      dialogBody.append(voice);
    }
    if (plan.foreignPlugins.length) {
      const other = document.createElement('p');
      other.textContent = `Сторонние плагины: ${plan.foreignPlugins.join(', ')}.`;
      dialogBody.append(other);
    }
    if (canApply && plan.applicable) {
      const apply = document.createElement('button');
      apply.className = 'plate primary';
      apply.type = 'button';
      apply.textContent = 'Применить изменения';
      apply.addEventListener('click', () => {
        dialog.close();
        send('apply');
      });
      dialogBody.append(apply);
    }
    openDialog('План изменений');
  }

  screen.addEventListener('click', event => {
    const button = event.target.closest('button[data-action]');
    if (!button) return;
    const { action } = button.dataset;
    if (!['folder', 'install', 'native-remove', 'native-play', 'report'].includes(action)) return;
    event.stopPropagation();
    if (action === 'report') { send('feedback', {uiLanguage:document.documentElement.lang}); return; }
    if (action === 'folder') {
      showGame({ ...game, status: 'checking' });
      send('choose-folder');
    }
    if (action === 'native-remove') showRemoval();
    if (action === 'native-play') send('play');
    if (action === 'install') {
      if (game.status === 'interrupted') { send('recover'); return; }
      openSetup();
    }
  });

  bridge.addEventListener('message', ({ data }) => {
    if (data.kind === 'catalog') {
      canApply = data.canApply;
      available = data.profiles;
      screen.querySelector('.pack-version').textContent = data.release ?? '';
    }
    if (data.kind === 'archive-imported') {
      const pick = [...dialogBody.querySelectorAll('[data-archive]')].find(button => button.dataset.archive === data.name);
      if (pick) { pick.disabled = true; pick.textContent = 'Архив проверен'; }
    }
    if (data.kind === 'transfer') showTransfer(data.value);
    if (data.kind === 'launcher-transfer') showTransfer(data.value, false, 'Обновляем лаунчер');
    if (data.kind === 'dependency-progress') showTransfer(data.value, false);
    if (data.kind === 'install-progress') {
      const title = data.target === 'fixed' ? 'Устанавливаем исправленную ваниль' :
        data.target === 'full' ? 'Устанавливаем полную сборку' : 'Восстанавливаем игру';
      showTaskProgress(screen, title, data.percent, data.phase);
    }
    if (['pack-received', 'transfer-stopped', 'transfer-error'].includes(data.kind)) {
      stopProgress();
      const result = document.createElement('p');
      result.textContent = data.kind === 'pack-received' ? `Файлы выпуска ${data.version} проверены.` :
        data.message ?? 'Скачанная часть сохранена.';
      dialogBody.replaceChildren(result);
      if (data.kind !== 'pack-received') {
        const resume = document.createElement('button');
        resume.textContent = 'Продолжить загрузку';
        resume.className = 'plate primary';
        resume.onclick = () => { dialog.close(); send('get-pack', {setup:data.setup}); };
        dialogBody.append(resume);
      }
      if (dialog.open) dialog.close();
      if (data.kind === 'pack-received' && data.setup) { openSetup(true); return; }
      openDialog(data.kind === 'pack-received' ? 'Сборка скачана' : 'Загрузка остановлена', 'install');
    }
    if (data.kind === 'ready') {
      canApply = data.canApply;
      canPlay = data.canPlay;
      canAcquire = data.canAcquire;
      inspectPlans = data.inspectPlans;
      available = data.profiles;
      screen.querySelector('.launcher-version span').textContent = data.launcherVersion;
      const packVersion = screen.querySelector('.pack-version');
      packVersion.textContent = data.release ?? '';
      packVersion.setAttribute('aria-label', data.release ? `Версия каталога ${data.release}` : '');
      screen.dataset.runtime = data.runtime;
      screen.dataset.dpi = data.dpi;
      screen.dataset.startup = data.elapsedMs;
      screen.dataset.clientWidth = data.clientWidth;
      screen.dataset.clientHeight = data.clientHeight;
      screen.dataset.zoom = data.zoom;
    }
    if (['game', 'ready', 'cancelled'].includes(data.kind)) {
      showGame(data.game);
      if (reopenSetup) {
        reopenSetup = false;
        if (['ready','installed','catalog-missing'].includes(game.status)) openSetup();
      }
    }
    if (data.kind === 'copies') showCopies(data.copies);
    if (data.kind === 'feed') showFeed(data);
    if (data.kind === 'plan') {
      stopProgress();
      if (dialog.open) dialog.close();
      showPlan(data.plan);
    }
    if (data.kind === 'working') {
      if (dialog.open) dialog.close();
      transferring = data.pausable === true;
      transferPause.hidden = !transferring;
      showTaskProgress(screen, 'Подготовка', null, data.message ?? 'Проверяем файлы…');
    }
    if (data.kind === 'applied') {
      stopProgress();
      if (!inspectPlans && !['clean','recovered'].includes(data.target)) return;
      const note = document.createElement('p');
      note.textContent = data.target === 'clean' ? 'Сборка удалена. Исходные файлы восстановлены.'
        : data.target === 'recovered' ? 'Восстановлено состояние до прерванной операции.'
        : 'Сборка установлена.';
      dialogBody.replaceChildren(note);
      if (data.target !== 'clean' && data.target !== 'recovered' && game.installed) {
        const language = document.createElement('p');
        language.textContent = game.installed.language === 'ru'
          ? 'Выберите русский текст в настройках игры.'
          : 'Проверьте, что в настройках игры выбран английский текст.';
        dialogBody.append(language);
      }
      if (dialog.open) dialog.close();
      openDialog('Готово');
    }
    if (data.kind === 'error') {
      stopProgress();
      const message = document.createElement('p');
      message.textContent = data.message;
      dialogBody.replaceChildren(message);
      if (dialog.open) dialog.close();
      openDialog('Проверка установки');
    }
  });
  showGame(game);
  send('ready');
  Promise.allSettled([document.fonts.ready, ...Array.from(screen.querySelectorAll('img'), img => img.decode())])
    .then(() => send('ui-painted'));
})();
