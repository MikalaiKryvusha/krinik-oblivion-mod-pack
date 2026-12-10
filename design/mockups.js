const variants = [
  { id: 'archive', name: 'Архив' },
  { id: 'watch', name: 'Дозор' },
  { id: 'atlas', name: 'Атлас' },
  { id: 'seal', name: 'Багряная печать' },
];

const sections = [
  ['install', 'Установка'],
  ['mods', 'Моды'],
  ['updates', 'Обновления'],
  ['report', 'Отчёт'],
];

const previews = document.querySelector('#previews');
const dialog = document.querySelector('#preview-dialog');

for (const { id, name } of variants) {
  const section = document.createElement('section');
  section.className = 'preview';
  section.innerHTML = `
    <h1 class="preview-label">${name}</h1>
    <article class="launcher ${id}" data-screen="${id}" aria-label="KOMP · ${name}">
      <header class="top">
        <div class="brand"><span class="mark" aria-hidden="true"></span><strong>KOMP</strong></div>
        <nav aria-label="Лаунчер">
          ${sections.map(([key, label]) => `<button type="button" class="tab" data-action="${key}" ${key === 'install' ? 'aria-current="page"' : ''}>${label}</button>`).join('')}
        </nav>
        <div class="chrome" aria-hidden="true"><span>−</span><span>×</span></div>
      </header>
      <div class="scene">
        <div class="scene-copy">
          <span class="scene-emblem" aria-hidden="true"></span>
          <p>KRINIK OBLIVION</p>
          <strong>Mod Pack</strong>
        </div>
      </div>
      <form class="workspace">
        <div class="intro">
          <p>Oblivion Remastered</p>
          <h2>Установка сборки</h2>
        </div>
        <div class="game">
          <span class="status-dot" aria-hidden="true"></span>
          <div class="game-name"><strong>Игра найдена</strong><small>Oblivion Remastered</small></div>
          <button type="button" class="text-button" data-action="folder">Сменить папку</button>
        </div>
        <fieldset class="editions">
          <legend>Сборка</legend>
          <div class="profiles">
            <label class="profile">
              <input type="radio" name="pack" value="Исправленная ваниль">
              <span><strong>Исправленная ваниль</strong><small>UORP, OblivionPerfFix и загрузчики</small></span>
            </label>
            <label class="profile">
              <input type="radio" name="pack" value="Полная сборка" checked>
              <span><strong>Полная сборка</strong><small>Исправленная ваниль и дополнительные моды</small></span>
            </label>
          </div>
        </fieldset>
        <div class="locale">
          <fieldset>
            <legend>Язык текста</legend>
            <div class="segments">
              <label><input type="radio" name="language" value="Русский" checked><span>Русский</span></label>
              <label><input type="radio" name="language" value="Английский"><span>Английский</span></label>
            </div>
          </fieldset>
          <label class="voice">
            <span>Озвучка</span>
            <select name="voice">
              <option>Оригинальная</option>
              <option>Русская (пример 1)</option>
              <option>Русская (пример 2)</option>
            </select>
          </label>
        </div>
        <footer class="actions">
          <p>Файлы сборки загрузятся с GitHub.</p>
          <button type="submit" class="primary">Установить сборку <span aria-hidden="true">↓</span></button>
        </footer>
      </form>
    </article>`;
  previews.append(section);
}

const details = {
  mods: ['Моды', 'В списке модов можно будет прочитать описания и выбрать, какие моды включить. Состав зависит от выбранной сборки.'],
  updates: ['Обновления', 'Лаунчер сможет отдельно проверять обновления сборки и самого лаунчера.'],
  report: ['Отчёт', 'Лаунчер соберёт отчёт о работе сборки. Игрок сможет открыть его перед отправкой автору.'],
  folder: ['Папка игры', 'В лаунчере эта кнопка откроет окно выбора папки Oblivion Remastered.'],
};

function showDialog(title, message) {
  dialog.querySelector('#dialog-title').textContent = title;
  dialog.querySelector('#dialog-text').textContent = message;
  dialog.showModal();
}

previews.addEventListener('click', (event) => {
  const action = event.target.closest('button[data-action]')?.dataset.action;
  const detail = details[action];
  if (detail) showDialog(...detail);
});

previews.addEventListener('submit', (event) => {
  event.preventDefault();
  const choices = new FormData(event.target);
  showDialog('Выбранные настройки', [
    choices.get('pack'),
    `Язык текста: ${choices.get('language')}.`,
    `Озвучка: ${choices.get('voice')}.`,
    'Это предварительный просмотр.',
  ].join('\n'));
});
