const profiles = {
  fixed: { name: 'Исправленная ваниль', note: 'UORP, OblivionPerfFix и загрузчики' },
  full: { name: 'Полная сборка', note: 'Исправленная ваниль и дополнительные моды' },
};

function brand(packVersion = '') {
  return `
    <div class="brand">
      <span class="brand-name">Krinik Oblivion</span>
      <span class="brand-sub">Mod Pack</span>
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
const modes = [
  ['mods', 'Моды'],
  ['updates', 'Обновления'],
  ['report', 'Отчёт'],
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

// Each variant shares the same game and installation state. Only the arrangement changes.
const previews = [
  {
    id: 'stronghold',
    name: 'Имперская застава',
    content: `
      ${brand('0.1.0')}
      <div class="stronghold-status">
        ${status}
        <p class="launcher-version">Лаунчер <span>1.0.0</span></p>
      </div>
      <div class="rail" aria-label="Установка и разделы лаунчера">
        ${actions()}
        <div class="install-group">${setup()}${install}</div>
      </div>
      <button class="plate about-button" type="button" data-action="about">О сборке</button>`,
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
const voices = ['Оригинальная', 'Русская (вариант 1)', 'Русская (вариант 2)'];

const requestedScreen = new URLSearchParams(location.search).get('screen');
const focused = previews.find(({ id }) => id === requestedScreen);
document.body.classList.toggle('single-preview', Boolean(focused));

for (const { id, name, content } of focused ? [focused] : previews) {
  const section = document.createElement('section');
  section.className = 'preview';
  section.innerHTML = `
    <h1 class="preview-label">${name}</h1>
    <article class="launcher ${id}" data-screen="${id}" aria-label="KOMP · ${name}">${content}</article>`;
  const launcher = section.querySelector('.launcher');
  preference.set(launcher, { pack: 'full', language: 'ru', voice: voices[0] });
  previewRoot.append(section);
}

const messages = {
  folder: ['Папка игры', 'В лаунчере эта кнопка откроет окно выбора папки Oblivion Remastered.'],
  mods: ['Моды', 'В списке можно будет прочитать, что меняет каждый мод, и выбрать, какие необязательные моды включить.'],
  updates: ['Обновления', 'В этом разделе лаунчер будет проверять обновления сборки и самого лаунчера.'],
  report: ['Отчёт', 'Игрок сможет просмотреть отчёт о работе сборки перед отправкой автору.'],
};

function updateSetup(launcher) {
  const { pack, language } = preference.get(launcher);
  launcher.querySelector('[data-pack-name]').textContent = profiles[pack].name;
  launcher.querySelector('[data-text-language]').textContent = languageNames[language];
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
      <div><dt>Почта</dt><dd><a href="mailto:kotkrinik@yandex.ru">kotkrinik@yandex.ru</a></dd></div>
      <div><dt>Репозиторий проекта</dt><dd><a href="https://github.com/MikalaiKryvusha/krinik-oblivion-mod-pack" target="_blank" rel="noopener noreferrer">https://github.com/MikalaiKryvusha/krinik-oblivion-mod-pack</a></dd></div>
      <div><dt>GitHub автора</dt><dd><a href="https://github.com/MikalaiKryvusha" target="_blank" rel="noopener noreferrer">https://github.com/MikalaiKryvusha</a></dd></div>
    </dl>`;
  openDialog('О сборке', 'about');
}

function showSummary(state) {
  const list = document.createElement('dl');
  list.className = 'summary';
  for (const [label, value] of [
    ['Сборка', profiles[state.pack].name],
    ['Язык текста', languageNames[state.language]],
    ['Озвучка', state.voice],
  ]) {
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

function showSetup(launcher) {
  const state = preference.get(launcher);
  dialogBody.innerHTML = `
    <form class="dialog-form">
      ${choices('dialog-pack')}
      <div class="preferences">
        <label>Язык текста<select name="language"><option value="ru">Русский</option><option value="en">Английский</option></select></label>
        <label>Озвучка<select name="voice">${voices.map(voice => `<option>${voice}</option>`).join('')}</select></label>
      </div>
      <button class="plate primary" type="submit">Применить</button>
    </form>`;
  const form = dialogBody.querySelector('form');
  form.elements['dialog-pack'].value = state.pack;
  form.elements.language.value = state.language;
  form.elements.voice.value = state.voice;
  form.addEventListener('submit', event => {
    event.preventDefault();
    const values = new FormData(form);
    preference.set(launcher, {
      pack: values.get('dialog-pack'),
      language: values.get('language'),
      voice: values.get('voice'),
    });
    updateSetup(launcher);
    dialog.close();
  });
  openDialog('Сборка, язык текста и озвучка');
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
  if (action === 'setup') {
    showSetup(launcher);
  } else if (action === 'install') {
    showSummary(preference.get(launcher));
  } else if (action === 'about') {
    showAbout();
  } else {
    const [title, text] = messages[action];
    const paragraph = document.createElement('p');
    paragraph.textContent = text;
    dialogBody.replaceChildren(paragraph);
    openDialog(title);
  }
});
