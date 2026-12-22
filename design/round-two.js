const profiles = {
  fixed: { name: 'Исправленная ваниль', note: 'Исправляет ошибки игры и дополнений, сохраняя привычный игровой процесс.' },
  full: { name: 'Полная сборка Krinik Oblivion Mod Pack', note: 'Меняет игровой процесс, делает игру удобнее и даёт больше поводов исследовать живой мир Сиродила.' },
};

function brand(packVersion = '') {
  return `
    <div class="brand">
      <img class="brand-logo" src="assets/komp-logo-white.webp" alt="Krinik Oblivion Mod Pack" width="1884" height="835">
      ${packVersion ? `<span class="pack-version" aria-label="Пример версии сборки ${packVersion}">${packVersion}</span>` : ''}
    </div>`;
}

const status = `
  <div class="game-status">
    <span class="status-dot" aria-hidden="true"></span>
    <span><strong>Игра найдена</strong><small>Oblivion Remastered</small></span>
    <button class="text-action" type="button" data-action="folder">Сменить папку</button>
  </div>`;

const install = '<button class="plate primary" type="button" data-action="install">Установить сборку</button>';
const route = new URLSearchParams(location.search);
const previewState = route.get('state');
// Replay a known pair of releases for the next launcher's KUIPS comparison.
const priorityDemo = ['notice', 'compact'].includes(route.get('priority'));
const modes = [
  ['mods', 'Моды'],
  ['updates', 'Обновления'],
  ['report', 'Отзыв'],
];

function actions(className = '') {
  return `<nav class="actions ${className}" aria-label="Разделы лаунчера">${modes.map(([id, name]) =>
    `<button class="plate" type="button" data-action="${id}">${name}</button>`
  ).join('')}</nav>`;
}

function setup() {
  return `
    <button class="setup" type="button" data-action="setup">
      <span data-pack-name>Полная сборка</span>
      <span data-text-language>Русский текст</span>
      <span class="setup-arrow" aria-hidden="true">⌄</span>
    </button>`;
}

function choices(group) {
  return `<fieldset class="profiles"><legend>Вариант сборки</legend>${Object.entries(profiles).map(([id, profile]) =>
    `<label class="profile">
      <input type="radio" name="${group}" value="${id}" ${id === 'full' ? 'checked' : ''}>
      <span class="profile-copy"><strong>${profile.name}</strong><small>${profile.note}</small></span>
    </label>`
  ).join('')}</fieldset>`;
}

function updateNotices({ packVersion, launcherVersion }) {
  const notices = [];
  // Prototype 1.1.0. GitHub renders release headings without IDs.
  // The interface picker sets the matching fragment on every language change.
  const notes = tag => `<a class="release-notes" data-tag="${tag}" target="_blank" rel="noopener noreferrer">Что нового</a>`;
  const waiting = priorityDemo && packVersion && launcherVersion;
  if (packVersion && !waiting) notices.push(`
    <li><p>Новая версия сборки <strong>${packVersion}</strong></p>
    <button class="plate" type="button" data-action="pack-update">Обновить сборку</button>
    ${notes('v' + packVersion)}</li>`);
  if (launcherVersion) notices.push(`
    <li><p>Новая версия лаунчера <strong>${launcherVersion}</strong></p>
    <button class="plate" type="button" data-action="launcher-update">Обновить лаунчер</button>
    ${notes('launcher-v' + launcherVersion)}</li>`);
  if (waiting && route.get('priority') === 'notice') notices.push(`
    <li class="pack-waiting">
      <p>Новая версия сборки <strong>${packVersion}</strong></p>
      <span class="update-requirement">Требуется обновление лаунчера</span>
      ${notes('v' + packVersion)}
    </li>`);
  return notices.length
    ? `<ul class="update-notices update-list" aria-label="Доступные обновления">${notices.join('')}</ul>`
    : '';
}

function stronghold() {
  const installed = priorityDemo || ['installed', 'installed-updates', 'pack-update'].includes(previewState);
  // Николай 2026-12-11 22:58 (кадр окна 0.2.0) и 22:59 «другие убирай»: у установленной сборки один расклад — «⚙ Настройки сборки» узкой
  // плашкой по центру над «Играть»; варианты «Две кнопки рядом» и «Играть и шестерёнка» сняты с листа.
  const playButton = '<button class="plate primary menu-play" type="button" data-action="play">Играть</button>';
  const settingsButton = '<button class="plate build-settings" type="button" data-action="setup">Настройки сборки</button>';
  const actionMenu = installed ? `<div class="rail menu-conan">${playButton}${settingsButton}</div>` : '';
  const matchPackUpdate = ['installed-updates', 'pack-update'].includes(previewState);
  const hasLauncherUpdate = ['installed-updates', 'launcher-update'].includes(previewState);
  const publishedExample = route.get('example') === 'published';
  return `
    <div class="stronghold-heading">
      ${brand(priorityDemo && previewState === 'installed' ? '0.4.1' : publishedExample ? '0.3.0' : '0.4.0')}
      ${updateNotices({ packVersion: matchPackUpdate ? (publishedExample ? '0.4.0' : '0.4.1') : null,
        launcherVersion: hasLauncherUpdate ? (priorityDemo ? '0.4.1' : publishedExample ? '0.4.0' : '1.1.0') : null })}
    </div>
    <div class="stronghold-status">
      <div class="window-controls" aria-hidden="true">
        <span class="window-control window-language">RU <span class="window-icon icon-chevron"></span></span>
        <span class="window-control"><span class="window-icon icon-minimize"></span></span>
        <span class="window-control"><span class="window-icon icon-close"></span></span>
      </div>
      <p class="launcher-version">Лаунчер <span>${publishedExample ? '0.3.0' : hasLauncherUpdate ? '0.4.0' : priorityDemo ? '0.4.1' : '1.1.0'}</span></p>
    </div>
    ${actionMenu || `<div class="rail" aria-label="Установка и действия со сборкой">
      <div class="install-status${installed ? ' installed-status' : ''}">
        <span class="status-dot" aria-hidden="true"></span>
        <div class="detected-game${installed ? ' installed-game' : ''}">
          <strong>${installed ? 'Сборка установлена' : 'Oblivion Remastered'}</strong>
          <small>Версия игры: 1.512.105.0 · билд 237883</small>
          <small>Папка игры: D:\\Games\\Oblivion Remastered</small>
        </div>
        <button class="text-action" type="button" data-action="folder">Сменить папку</button>
      </div>
      ${installed ? '<button class="plate build-settings" type="button" data-action="setup">Настройки сборки</button>' : ''}
      ${installed ? '<button class="plate primary" type="button" data-action="play">Играть</button>' : install}
    </div>`}
    <section class="task-progress" aria-live="polite" hidden>
      <div class="task-heading"><strong></strong><span></span></div>
      <progress max="100" aria-label="Ход установки"></progress>
      <small></small>
    </section>
    <button class="plate about-button" type="button" data-action="about">О сборке</button>
    <button class="plate about-button guide-button" type="button" data-action="guide">Руководство</button>
    <button class="plate about-button feedback-button" type="button" data-action="report">Отзыв</button>`;
}

function showTaskProgress(launcher, title, percent, detail = '') {
  const task = launcher.querySelector('.task-progress');
  if (!task) return;
  task.hidden = !title;
  launcher.classList.toggle('has-task', !!title);
  if (!title) return;
  task.querySelector('strong').textContent = title;
  task.querySelector('.task-heading span').textContent = Number.isFinite(percent) ? Math.floor(percent) + '%' : '';
  const bar = task.querySelector('progress');
  if (Number.isFinite(percent)) bar.value = percent;
  else bar.removeAttribute('value');
  const note = task.querySelector('small');
  note.textContent = detail;
  note.hidden = !detail;
}

function exampleInstall(launcher) {
  showTaskProgress(launcher, 'Устанавливаем исправленную ваниль', 64, 'Подготавливаем русский перевод');
}

// The comparison opens with the game found, before the first installation.
const previews = [
  {
    id: 'stronghold',
    name: 'Имперская застава',
    content: stronghold(),
  },
  {
    id: 'title-screen',
    name: 'Титульный экран',
    content: `
      ${brand()}
      ${status}
      <div class="title-controls">
        ${setup()}
        <div class="command-bar">${install}${actions()}</div>
      </div>`,
  },
  {
    id: 'chronicle',
    name: 'Дневник',
    content: `
      ${brand()}
      ${status}
      <div class="journal">
        <h2>Подготовка к установке</h2>
        ${choices('chronicle-pack')}
        ${setup()}
        ${install}
      </div>
      ${actions('side-actions')}`,
  },
  {
    id: 'imperial-seal',
    name: 'Имперская печать',
    content: `
      ${brand()}
      ${status}
      ${actions('side-actions')}
      <div class="seal-controls">
        ${choices('imperial-seal-pack')}
        <div class="seal-install">${setup()}${install}</div>
      </div>`,
  },
];

const previewRoot = document.querySelector('#previews');
const dialog = document.querySelector('#details');
const dialogTitle = dialog.querySelector('#dialog-title');
const dialogBody = dialog.querySelector('#dialog-body');
const preference = new WeakMap();
const languageNames = { ru: 'Русский текст', en: 'Английский текст' };
const voices = ['Оригинальная', 'SynthVoiceRu'];

const requestedScreen = route.get('screen');
const focused = previews.find(({ id }) => id === requestedScreen);
document.body.classList.toggle('single-preview', Boolean(focused));

for (const { id, name, content } of focused ? [focused] : previews) {
  const section = document.createElement('section');
  section.className = 'preview';
  section.innerHTML = `
    <h1 class="preview-label">${name}</h1>
    <article class="launcher ${id}" data-screen="${id}" aria-label="KOMP · ${name}">${content}</article>`;
  const launcher = section.querySelector('.launcher');
  preference.set(launcher, { pack: 'full', language: route.get('text') === 'en' ? 'en' : 'ru',
    voice: route.get('voice') === 'original' ? voices[0] : voices[1] });
  previewRoot.append(section);
  if (id === 'stronghold' && previewState === 'install-progress') exampleInstall(launcher);
  if (id === 'stronghold' && previewState === 'download-progress')
    showTaskProgress(launcher, 'Скачиваем файлы сборки', 42, '2,1 из 5 ГБ · 24 МБ/с · прошло 1:30 · осталось 2:04');
}

const messages = {
  folder: ['Папка игры', 'В лаунчере эта кнопка откроет окно выбора папки Oblivion Remastered.'],
  mods: ['Моды', 'В списке можно будет прочитать, что меняет каждый мод, и выбрать, какие необязательные моды включить.'],
  updates: ['Обновления', 'В этом разделе лаунчер будет проверять обновления сборки и самого лаунчера.'],
  report: ['Отзыв', 'В лаунчере здесь открывается окно отзыва. Вы можете написать Кринику и по желанию собрать журналы игры.'],
  guide: ['Руководство', 'В лаунчере эта кнопка открывает руководство игрока.'],
  play: ['Запуск игры', 'Эта кнопка запускает Oblivion Remastered с установленной сборкой.'],
  'pack-update': ['Обновление сборки', 'Доступна версия сборки 0.4.1.'],
  'launcher-update': ['Обновление лаунчера', 'Доступна версия лаунчера 1.1.0.'],
};

function updateSetup(launcher) {
  const { pack, language } = preference.get(launcher);
  const packText = launcher.querySelector('[data-pack-name]');
  const languageText = launcher.querySelector('[data-text-language]');
  if (packText) packText.textContent = profiles[pack].name;
  if (languageText) languageText.textContent = languageNames[language];
  const inlineChoice = launcher.querySelector(`.profile input[value="${pack}"]`);
  if (inlineChoice) inlineChoice.checked = true;
}

function openDialog(title, surface = 'default') {
  dialogTitle.textContent = title;
  dialog.dataset.surface = surface;
  dialog.showModal();
}

function showAbout() {
  dialogBody.innerHTML = `
    <p class="about-author"><strong>Николай Кривуша</strong><span>Автор Krinik Oblivion Mod Pack</span></p>
    <dl class="about-links">
      <div><dt>Почта</dt><dd><a href="mailto:kotkrinik@yandex.ru" target="_blank" rel="noopener noreferrer">kotkrinik@yandex.ru</a></dd></div>
      <div><dt>Репозиторий проекта</dt><dd><a href="https://github.com/MikalaiKryvusha/krinik-oblivion-mod-pack" target="_blank" rel="noopener noreferrer">https://github.com/MikalaiKryvusha/krinik-oblivion-mod-pack</a></dd></div>
      <div><dt>GitHub автора</dt><dd><a href="https://github.com/MikalaiKryvusha" target="_blank" rel="noopener noreferrer">https://github.com/MikalaiKryvusha</a></dd></div>
    </dl>`;
  openDialog('О сборке', 'about');
}

// Как у Conan и в окне 0.2.0 (showRemoval → showPlan): «Удалить сборку» задаёт один вопрос, «Нет» по умолчанию; лаунчер остаётся открытым.
function showRemoval() {
  dialogBody.innerHTML = `
    <p class="remove-question">Удалить сборку Krinik Oblivion Mod Pack и вернуть игру в тот вид, в каком она была до установки сборки? Сохранения останутся на месте. Закройте игру перед удалением.</p>
    <div class="native-answers">
      <button class="plate answer" type="button" data-answer="yes">Да</button>
      <button class="plate answer" type="button" data-answer="no">Нет</button>
    </div>`;
  dialogBody.querySelectorAll('[data-answer]').forEach(button => { button.onclick = () => dialog.close(); });
  openDialog('Удаление сборки', 'install');
}

// Окно отзыва (Николай 2026-12-11 23:00 «можешь в макет добавить вид подпрограммы отзыва» · «только починить его нужно»; 23:07 «кнопки
// вразнабой, непонятно, как ими пользоваться» · «нужно сильно упростить» · «чтобы отзыв написать - 5 кнопок - НОНСЕНС!!!»; 23:21 — одна кнопка
// «Написать письмо»: почтовая программа через Simple MAPI открывает письмо автору с текстом игрока и архивом журналов во вложении; почтовой
// программы с MAPI нет — письмо по ссылке mailto и Проводник с выделенным архивом). Поле, одна кнопка и строка состояния под ней.
// Строки состояния — те же, что в окне (github/feedback/FeedbackWindow.cs, Status). Кадр без почтовой программы — адрес «&mail=none».
const feedbackStatus = {
  hint: 'Почтовая программа откроет письмо Кринику с вашим текстом и архивом журналов игры.',
  mapi: 'Почтовая программа открыла письмо Кринику с журналами игры во вложении. Спасибо за отзыв!',
  mailto: 'Почтовая программа открыла письмо Кринику. Перетащите в письмо архив с журналами игры из окна Проводника.',
};

function showFeedback() {
  dialogBody.innerHTML = `
    <form class="feedback-form">
      <label class="feedback-note">Напишите отзыв, поделитесь идеями или сообщите об ошибке.
        <textarea rows="5"></textarea></label>
      <button class="plate primary send-feedback" type="button">Написать письмо</button>
      <p class="feedback-status">${feedbackStatus.hint}</p>
    </form>`;
  const form = dialogBody.querySelector('form');
  form.querySelector('.send-feedback').onclick = () => {
    const status = form.querySelector('.feedback-status');
    status.textContent = route.get('mail') === 'none' ? feedbackStatus.mailto : feedbackStatus.mapi;
    status.dataset.sent = '';
  };
  openDialog('Отзыв о сборке', 'feedback');
}

function showSummary(state, includeVoice = true) {
  const list = document.createElement('dl');
  list.className = 'summary';
  const selections = [
    ['Сборка', profiles[state.pack].name],
    ['Язык сборки', languageNames[state.language]],
  ];
  if (includeVoice) selections.push(['Озвучка', state.voice]);
  for (const [label, value] of selections) {
    const term = document.createElement('dt');
    term.textContent = label;
    const detail = document.createElement('dd');
    detail.textContent = value;
    list.append(term, detail);
  }
  const note = document.createElement('p');
  note.textContent = 'В макете можно проверить выбранные параметры.';
  dialogBody.replaceChildren(list, note);
  openDialog('Параметры установки');
}

function showSetup(launcher, installing = false, onPlan = null, available = null, folderPicker = null) {
  const state = preference.get(launcher);
  // Standalone Stronghold mockup only. The older bridge still uses paired profiles.
  const chooseVoice = launcher.matches('.stronghold') && !onPlan;
  dialogBody.innerHTML = `
    <form class="dialog-form">
      <label class="game-folder-label">Папка игры<span class="game-folder-field"><input name="gameFolder" type="text" spellcheck="false"><button type="button" class="folder-browse">Обзор…</button></span></label>
      <div class="preferences${chooseVoice ? '' : ' first-install-language'}">
        <label>${chooseVoice ? 'Язык текста' : 'Язык сборки'}<span class="select-field"><select name="language"><option value="ru">Русский</option><option value="en">Английский</option></select></span></label>
        ${chooseVoice ? `<label>Озвучка<span class="select-field"><select name="voice"><option value="${voices[0]}">Английская (оригинал)</option><option value="${voices[1]}">Русская (SynthVoiceRu)</option></select></span></label>` : ''}
      </div>
      ${choices('dialog-pack')}
      <div class="dialog-buttons">
        ${installing ? '' : '<button class="plate remove-pack" type="button">Удалить сборку</button>'}
        <button class="plate primary" type="submit">${installing ? 'Установить сборку' : 'Применить'}</button>
      </div>
    </form>`;
  const form = dialogBody.querySelector('form');
  const removeButton = form.querySelector('.remove-pack');
  if (removeButton) removeButton.onclick = () => { dialog.close(); showRemoval(); };
  if (form.elements.gameFolder) {
    const field = form.elements.gameFolder;
    field.value = folderPicker ? folderPicker.root ?? '' : state.gameFolder || 'D:\\Games\\Oblivion Remastered';
    field.readOnly = !!folderPicker;
    form.querySelector('.folder-browse').onclick = () => {
      if (folderPicker) { folderPicker.choose(); return; }
      const selected = window.prompt('Укажите полный путь к папке игры', field.value);
      if (selected?.trim()) field.value = selected.trim();
    };
  }
  const language = form.elements.language;
  const radios = [...form.querySelectorAll('input[name="dialog-pack"]')];
  if (available) {
    for (const option of language.options)
      option.hidden = option.disabled = !available.some(p => p.language === option.value);
  }
  language.value = state.language;
  if (language.selectedOptions[0]?.disabled)
    language.value = [...language.options].find(option => !option.disabled).value;
  form.elements['dialog-pack'].value = state.pack;
  function filterProfiles() {
    if (!available) return;
    for (const radio of radios) {
      radio.disabled = !available.some(p => p.id === radio.value && p.language === language.value);
      radio.closest('label').hidden = radio.disabled;
    }
    if (!radios.some(radio => radio.checked && !radio.disabled))
      radios.find(radio => !radio.disabled).checked = true;
  }
  language.addEventListener('change', filterProfiles);
  filterProfiles();
  if (form.elements.voice) form.elements.voice.value = state.voice;
  form.addEventListener('submit', event => {
    event.preventDefault();
    const values = new FormData(form);
    const updated = {
      gameFolder: values.get('gameFolder') ?? state.gameFolder,
      pack: values.get('dialog-pack'),
      language: values.get('language'),
      voice: values.get('voice') ?? (values.get('language') === 'ru' ? voices[1] : voices[0]),
    };
    preference.set(launcher, updated);
    if (updated.gameFolder) {
      const pathLine = launcher.querySelector('.detected-game small:last-child');
      if (pathLine) pathLine.textContent = 'Папка игры: ' + updated.gameFolder;
    }
    updateSetup(launcher);
    dialog.close();
    if (onPlan) onPlan(updated);
    else if (installing && launcher.matches('.stronghold')) exampleInstall(launcher);
    else if (installing) showSummary(updated, false);
  });
  const title = installing ? 'Установка сборки' : 'Настройки сборки';

  openDialog(title, 'install');
}

previewRoot.addEventListener('change', event => {
  if (!event.target.matches('.profile input')) return;
  const launcher = event.target.closest('.launcher');
  preference.get(launcher).pack = event.target.value;
  updateSetup(launcher);
});

previewRoot.addEventListener('click', event => {
  const button = event.target.closest('button[data-action]');
  if (!button) return;
  const launcher = button.closest('.launcher');
  const { action } = button.dataset;
  if (priorityDemo && ['launcher-update', 'pack-update'].includes(action)) {
    const next = new URL(location.href);
    const pendingPack = previewState === 'installed-updates';
    next.searchParams.set('state', pendingPack ? 'pack-update' : 'installed');
    next.searchParams.set('ui', document.documentElement.lang);
    location.assign(next);
    return;
  }
  if (action === 'setup') {
    showSetup(launcher);
  } else if (action === 'install' && launcher.matches('.stronghold')) {
    showSetup(launcher, true);
  } else if (action === 'install') {
    showSummary(preference.get(launcher));
  } else if (action === 'about') {
    showAbout();
  } else if (action === 'report') {
    showFeedback();
  } else {
    const [title, text] = messages[action];
    const paragraph = document.createElement('p');
    paragraph.textContent = text;
    dialogBody.replaceChildren(paragraph);
    openDialog(title);
  }
});
