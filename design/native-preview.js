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
  status.append(version);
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
  let canPlay = false;
  let available = [];
  const notices = document.createElement('section');
  notices.className = 'update-notices';
  notices.setAttribute('aria-live', 'polite');
  notices.hidden = true;
  screen.querySelector('.stronghold-heading').append(notices);
  const feedLabels = {
    checking: 'Проверяем выпуски KOMP…',
    empty: 'В канале пока нет выпусков сборки.',
    unsupported: 'Для этой версии игры пока нет выпуска.',
    'deluxe-missing': 'Для этого выпуска нужны файлы Deluxe.',
    offline: 'Не удалось связаться с каналом выпусков.',
    invalid: 'Не удалось проверить описание выпуска.',
  };
  function showFeed(data) {
    if ((game.root ?? null) !== data.root || ['checking', 'searching'].includes(game.status)) return;
    notices.replaceChildren();
    notices.dataset.feed = data.status;
    const lines = [];
    if (data.pack) {
      lines.push(`Доступна сборка ${data.pack.asset.version} для игры ${data.pack.gameVersion} · билд ${data.pack.build}`);
    } else if (feedLabels[data.status]) lines.push(feedLabels[data.status]);
    if (data.launcher) lines.push(`Доступен лаунчер ${data.launcher}`);
    if (data.partial) lines.push('Некоторые записи канала не прошли проверку.');
    for (const text of lines) {
      const line = document.createElement('p');
      line.textContent = text;
      notices.append(line);
    }
    if (data.partial || data.status === 'offline' || data.status === 'invalid') {
      const retry = document.createElement('button');
      retry.className = 'plate';
      retry.textContent = 'Проверить ещё раз';
      retry.onclick = () => send('retry-feed');
      notices.append(retry);
    }
    notices.hidden = !lines.length;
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
    restore: 'Вернуть исходный файл', remove: 'Удалить', conflict: 'Конфликт',
  };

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
    statusText.textContent = gameLabels[game.status];
    version.textContent = game.version ? `Версия ${game.version} · билд ${game.build}` : '';
    version.hidden = !game.version;
    if (game.root) status.title = game.root;
    else status.removeAttribute('title');
    folder.textContent = game.root ? 'Сменить папку' : 'Выбрать папку';
    folder.disabled = game.status === 'searching' || game.status === 'checking';
    primary.classList.toggle('primary', !canPlay || game.status !== 'installed');
    primary.classList.toggle('build-settings', canPlay && game.status === 'installed');
    primary.disabled = game.status !== 'ready' && game.status !== 'installed' &&
      !(canApply && game.status === 'interrupted');
    primary.textContent = game.status === 'installed' ? 'Настройка сборки' : 'Установить сборку';
    if (game.status === 'interrupted') primary.textContent = 'Восстановить сборку';
    remove.hidden = game.status !== 'installed';
    play.hidden = !canPlay || game.status !== 'installed';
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
    if (Object.keys(plan.archives).length) {
      const instruction = document.createElement('p');
      instruction.textContent = 'Скачайте архивы по ссылкам и поместите их в папку payload рядом с каталогом сборки.';
      const archives = document.createElement('ul');
      for (const [file, archive] of Object.entries(plan.archives)) {
        const row = document.createElement('li');
        const link = document.createElement('a');
        link.textContent = archive.title;
        link.href = archive.url;
        link.target = '_blank';
        link.rel = 'noopener noreferrer';
        row.append(link, ` · ${file}`);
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
    if (!['folder', 'install', 'native-remove', 'native-play'].includes(action)) return;
    event.stopPropagation();
    if (action === 'folder') {
      showGame({ ...game, status: 'checking' });
      send('choose-folder');
    }
    if (action === 'native-remove') showRemoval();
    if (action === 'native-play') send('play');
    if (action === 'install') {
      if (game.status === 'interrupted') { send('recover'); return; }
      if (game.installed) {
        const choice = preference.get(screen);
        choice.pack = game.installed.profile;
        choice.language = game.installed.language;
      }
      showSetup(screen, !game.installed, selection =>
        send('plan', { intent: 'install', target: selection.pack, language: selection.language }), available);
    }
  });

  bridge.addEventListener('message', ({ data }) => {
    if (data.kind === 'ready') {
      canApply = data.canApply;
      canPlay = data.canPlay;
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
    if (['game', 'ready', 'cancelled'].includes(data.kind)) showGame(data.game);
    if (data.kind === 'copies') showCopies(data.copies);
    if (data.kind === 'feed') showFeed(data);
    if (data.kind === 'plan') showPlan(data.plan);
    if (data.kind === 'working') {
      const note = document.createElement('p');
      note.textContent = 'Проверяем и применяем изменения.';
      dialogBody.replaceChildren(note);
      openDialog('Сборка');
    }
    if (data.kind === 'applied') {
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
      const message = document.createElement('p');
      message.textContent = data.message;
      dialogBody.replaceChildren(message);
      if (dialog.open) dialog.close();
      openDialog('Проверка установки');
    }
  });
  showGame(game);
  send('ready');
})();
