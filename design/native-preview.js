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
  let catalogRelease = null;
  // Page errors and main-button presses go to the launcher log (epic 78, bug 01 part 2 diagnosis; useful in reports).
  window.addEventListener('error', event => send('trace', { message: 'page error: ' + String(event.message).slice(0, 300) }));
  window.addEventListener('unhandledrejection', event => send('trace', { message: 'page rejection: ' + String(event.reason).slice(0, 300) }));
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
      // TEMP_MIGRATION 2026-12-28 | launcher 0.2.0 | from bundled same-version upgrades | label a local revision separately in the WebView | remove when PostFeed no longer sends localRevision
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
    outdated: 'Установлена прежняя версия сборки',
    ready: 'Игра найдена',
    installed: 'Сборка установлена',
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
    // Like Conan: the number under the logo is the INSTALLED pack's version; nothing installed — nothing shown
    // (owner 2026-12-11 19:30: «а нахуя вверху слева писать 0.2.0, если НИ СБОРКА НИ УСТАНОВЛЕНА»).
    const packVersion = screen.querySelector('.pack-version');
    if (packVersion) {
      packVersion.textContent = game.installed?.version ?? '';
      packVersion.setAttribute('aria-label', game.installed?.version ? `Установленная сборка ${game.installed.version}` : '');
    }
    statusText.textContent = ['ready', 'catalog-missing'].includes(game.status) ? 'Oblivion Remastered'
      : game.status === 'outdated' && game.installed?.version
        ? `Установлена сборка ${game.installed.version}, доступна ${catalogRelease ?? 'новая версия'}.`
        : gameLabels[game.status];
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
    // Bug 01, part 2 (epic 78): another release's installation is never a dead end — like Conan, the launcher reads the
    // installed version from the journal in the game folder and the main button updates it (setup → install over it).
    primary.disabled = !['ready','installed','catalog-missing'].includes(game.status) &&
      !(canApply && ['interrupted','outdated'].includes(game.status));
    primary.textContent = game.status === 'installed' ? 'Настройки сборки' : 'Установить сборку';
    if (game.status === 'interrupted') primary.textContent = 'Восстановить сборку';
    if (game.status === 'outdated') primary.textContent = 'Обновить сборку';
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

  // Like the Conan launcher: «Удалить сборку» leads straight to one question (showPlan) after the launcher checks the
  // installed files; no choice of «state after removal» here. Full → Fixed lives in «Настройки сборки», where the
  // player chooses the variant (epic 65, criterion 12). [NOT-TESTED]
  function showRemoval() {
    send('plan', { intent: 'remove', target: 'clean', language: game.installed.language });
  }

  // Like the Conan launcher (epic 78, plan 80; owner 2026-12-11 19:13–19:14): no window with the list of files.
  // Before a change the player gets one short question, «Нет» by default; the operations stay in the launcher log.
  // On a conflict only the files that block the change are listed, with their reason. [NOT-TESTED]
  function showPlan(plan) {
    const question = document.createElement('p');
    if (!plan.applicable) {
      question.textContent = 'Лаунчер не может продолжить: эти файлы игры изменены вне лаунчера. Верните их или проверьте целостность игры в Steam.';
      const conflicts = document.createElement('ul');
      conflicts.className = 'native-operations';
      for (const operation of plan.operations.filter(op => op.kind === 'conflict')) {
        const item = document.createElement('li');
        item.textContent = operation.reason ? `${operation.path} · ${operation.reason}` : operation.path;
        conflicts.append(item);
      }
      dialogBody.replaceChildren(question, conflicts);
      openDialog('Проверка установки');
      return;
    }
    question.textContent = plan.target === 'clean'
      ? 'Удалить сборку Krinik Oblivion Mod Pack и вернуть игру в тот вид, в каком она была до установки сборки? Сохранения останутся на месте. Закройте игру перед удалением.'
      : game.installed && game.installed.profile === 'full' && plan.target === 'fixed'
        ? 'Перейти на исправленную ваниль? Моды полной сборки будут удалены, сохранения останутся на месте. Закройте игру перед изменением.'
        : `Установить «${profiles[plan.target]?.name ?? plan.target}»? Лаунчер скачает ${formatBytes(plan.downloadBytes)}.`;
    dialogBody.replaceChildren(question);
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
    if (canApply) {
      const answers = document.createElement('div');
      answers.className = 'native-answers';
      const yes = document.createElement('button');
      yes.className = 'plate';
      yes.type = 'button';
      yes.textContent = 'Да';
      yes.addEventListener('click', () => { dialog.close(); send('apply'); });
      const no = document.createElement('button');
      no.className = 'plate primary';
      no.type = 'button';
      no.textContent = 'Нет';
      no.addEventListener('click', () => dialog.close());
      answers.append(yes, no);
      dialogBody.append(answers);
      openDialog(plan.target === 'clean' ? 'Удаление сборки' : 'Установка сборки', 'install');
      no.focus();
      return;
    }
    openDialog(plan.target === 'clean' ? 'Удаление сборки' : 'Установка сборки', 'install');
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
      send('trace', { message: `main button: status ${game.status}, disabled ${primary.disabled}, canApply ${canApply}` });
      if (game.status === 'interrupted') { send('recover'); return; }
      openSetup();
    }
  });

  bridge.addEventListener('message', ({ data }) => {
    if (data.kind === 'catalog') {
      canApply = data.canApply;
      available = data.profiles;
      catalogRelease = data.release ?? null;
      // The catalog can arrive after the game state: re-render so the main button and the label use the new
      // canApply and release (bug 01 part 2: the button stayed disabled, the label had no number). [NOT-TESTED]
      showGame(game);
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
