// The same Ivory page runs as a design preview and in the native read-only shell.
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
  let game = { status: 'unselected' };

  const gameLabels = {
    unselected: 'Выберите папку с игрой',
    searching: 'Ищем Oblivion Remastered',
    invalid: 'В этой папке игра не найдена',
    unsupported: 'Билд игры отсутствует в каталоге',
    incomplete: 'Состояние установки требует проверки',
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
    screen.dataset.nativeStatus = game.status;
    statusText.textContent = gameLabels[game.status];
    version.textContent = game.version ? `Версия ${game.version} · билд ${game.build}` : '';
    version.hidden = !game.version;
    if (game.root) status.title = game.root;
    else status.removeAttribute('title');
    folder.textContent = game.root ? 'Сменить папку' : 'Выбрать папку';
    folder.disabled = game.status === 'searching';
    primary.disabled = game.status !== 'ready' && game.status !== 'installed';
    primary.textContent = game.status === 'installed' ? 'Настройка сборки' : 'Установить сборку';
    remove.hidden = game.status !== 'installed';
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
          ${game.installed.profile === 'full' ? '<option value="fixed">Исправленная ваниль</option>' : ''}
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
    detail.textContent = plan.applicable ? `Данные для загрузки: ${plan.downloadBytes} байт.`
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
    if (plan.language === 'ru') {
      const voice = document.createElement('p');
      voice.textContent = 'Русская озвучка по умолчанию · SynthVoiceRu';
      dialogBody.append(voice);
    }
    if (plan.foreignPlugins.length) {
      const other = document.createElement('p');
      other.textContent = `Сторонние плагины: ${plan.foreignPlugins.join(', ')}.`;
      dialogBody.append(other);
    }
    openDialog('План изменений');
  }

  screen.addEventListener('click', event => {
    const button = event.target.closest('button[data-action]');
    if (!button) return;
    const { action } = button.dataset;
    if (!['folder', 'install', 'native-remove'].includes(action)) return;
    event.stopPropagation();
    if (action === 'folder') send('choose-folder');
    if (action === 'native-remove') showRemoval();
    if (action === 'install') {
      if (game.installed) {
        const choice = preference.get(screen);
        choice.pack = game.installed.profile;
        choice.language = game.installed.language;
      }
      showSetup(screen, !game.installed, selection =>
        send('plan', { intent: 'install', target: selection.pack, language: selection.language }));
    }
  });

  bridge.addEventListener('message', ({ data }) => {
    if (data.kind === 'game' || data.kind === 'ready') showGame(data.game);
    if (data.kind === 'ready') {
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
    if (data.kind === 'copies') showCopies(data.copies);
    if (data.kind === 'plan') showPlan(data.plan);
    if (data.kind === 'error') {
      const message = document.createElement('p');
      message.textContent = data.message;
      dialogBody.replaceChildren(message);
      openDialog('Проверка установки');
    }
  });
  showGame(game);
  send('ready');
})();
