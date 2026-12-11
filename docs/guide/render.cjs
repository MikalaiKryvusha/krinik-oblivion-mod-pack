'use strict'

const fs = require('node:fs')
const path = require('node:path')
const { createRequire } = require('node:module')

const root = path.resolve(__dirname, '../..')
const workspace = path.dirname(root)
const assetCache = new Map()
const translations = {
  ru: {
    contents: 'Содержание', catalog: 'Моды полной сборки', russianOnly: 'Только в русской версии',
    catalogIntro: 'В русском варианте 80 исходных проектов, в английском — 73. Названия ведут на страницы авторов. Варианты файлов одного проекта описаны вместе.',
    categories: ['Карты и путешествия', 'Свет и погода', 'Бой и снаряжение', 'Навыки и сбор ресурсов', 'Интерфейс и камера', 'Персонажи и доспехи', 'Русская локализация', 'Исправления и поддержка модов'],
  },
  en: {
    contents: 'Contents', catalog: 'Full mod catalog', russianOnly: 'Russian edition only',
    catalogIntro: 'The Russian edition includes 80 source projects and the English edition includes 73. Select a mod name to visit its author’s page. Each entry covers all the included files from that project.',
    categories: ['Maps and travel', 'Light and weather', 'Combat and equipment', 'Skills and gathering', 'Interface and camera', 'Characters and armor', 'Russian language', 'Fixes and mod support'],
  },
}

function escapeHtml(text) {
  return String(text).replace(/[&<>"']/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' })[c])
}

function inline(text) {
  const pattern = /\[([^\]]+)\]\((https?:\/\/[^\s)]+)\)/g
  let html = ''
  let end = 0
  for (const match of text.matchAll(pattern)) {
    html += escapeHtml(text.slice(end, match.index))
    html += '<a href="' + escapeHtml(match[2]) + '">' + escapeHtml(match[1]) + '</a>'
    end = match.index + match[0].length
  }
  return html + escapeHtml(text.slice(end))
}

function imageData(relativePath) {
  if (!assetCache.has(relativePath)) {
    const file = path.resolve(root, relativePath)
    if (path.relative(root, file).startsWith('..')) throw new Error('Image outside the repository: ' + relativePath)
    const mime = { '.jpg': 'image/jpeg', '.jpeg': 'image/jpeg', '.webp': 'image/webp', '.png': 'image/png' }[path.extname(file).toLowerCase()]
    if (!mime) throw new Error('Unsupported image type: ' + relativePath)
    assetCache.set(relativePath, 'data:' + mime + ';base64,' + fs.readFileSync(file).toString('base64'))
  }
  return assetCache.get(relativePath)
}

function sectionHtml(section) {
  let html = section.title ? '<h3>' + inline(section.title) + '</h3>' : ''
  if (section.body) html += section.body.split(/\n+/).map(s => '<p>' + inline(s) + '</p>').join('')
  if (section.steps?.length) html += '<ol>' + section.steps.map(s => '<li>' + inline(s) + '</li>').join('') + '</ol>'
  if (section.rows?.length) {
    const [head, ...rows] = section.rows
    html += '<table><thead><tr>' + head.map(s => '<th>' + inline(s) + '</th>').join('') + '</tr></thead><tbody>'
    html += rows.map(row => '<tr>' + row.map(s => '<td>' + inline(s) + '</td>').join('') + '</tr>').join('') + '</tbody></table>'
  }
  if (section.image) {
    const figureClass = section.image.endsWith('feedback-dialog.webp') ? ' class="feedback-window"' : ''
    html += '<figure' + figureClass + '><img src="' + imageData(section.image) + '" alt="' + escapeHtml(section.caption || section.title || '') + '">'
    if (section.caption) html += '<figcaption>' + inline(section.caption) + '</figcaption>'
    html += '</figure>'
  }
  return html
}

const css = `
@page {
  size: A4;
  margin: 15mm 17mm 17mm;
  background: #fffcf5;
  @top-left {content: "Krinik Oblivion Mod Pack"; color: #665748; font: 8pt Georgia,serif;}
  @top-right {content: "0.1.0"; color: #665748; font: 8pt "Segoe UI",sans-serif;}
  @bottom-right {content: counter(page) " / " counter(pages); color: #665748; font: 8pt "Segoe UI",sans-serif;}
}
@page:first { @top-left {content: none;} @top-right {content: none;} }
* {box-sizing: border-box;}
html { -webkit-print-color-adjust: exact; print-color-adjust: exact; }
body {margin: 0; color: #32271f; font: 10.4pt/1.44 "Segoe UI", Arial, sans-serif;}
h1,h2,h3,p,figure,ol {margin: 0;}
h1,h2,h3 {font-family: Georgia, "Times New Roman", serif; font-weight: normal; break-after: avoid;}
h1 {font-size: 30pt; line-height: 1.07; color: #36261a; margin: 5mm 0 2mm;}
h2 {font-size: 20pt; line-height: 1.12; color: #472e20; border-top: 1pt solid #a68b60; margin: 8mm 0 3mm; padding-top: 3mm;}
h3 {font-size: 14.5pt; line-height: 1.2; color: #654621; margin: 5mm 0 1.7mm;}
p {margin: 0 0 2.1mm; orphans: 2; widows: 2;}
a {color: #574119; text-decoration-color: #b7a079; text-underline-offset: 2px; overflow-wrap: anywhere;}
.hero {position: relative; height: 67mm; overflow: hidden; background: #41392e;}
.panorama {width: 100%; height: 100%; object-fit: cover; display: block;}
.shade {position: absolute; inset: 0; background: linear-gradient(90deg,rgba(18,16,14,.60),rgba(18,16,14,.13) 70%);}
.brand {position: absolute; width: 96mm; max-height: 55mm; object-fit: contain; left: 7mm; bottom: 8mm;}
.subtitle {font: 13pt/1.4 Georgia,serif; color: #655241; margin-bottom: 3mm;}
.front {margin-bottom: 4mm;}
.front h2 {margin-top: 5mm;}
.toc {columns: 2; column-gap: 9mm; padding: 0; margin: 0; list-style: none;}
.toc li {break-inside: avoid; margin: 0 0 2mm; line-height: 1.35;}
.toc a {text-decoration: none; border-bottom: .45pt solid #c0aa8a;}
.intro {font-family: Georgia,serif; font-size: 12pt; color: #5f4a38;}
article:first-of-type > h2 {margin-top: 0;}
ol {padding-left: 7mm; margin-bottom: 2.2mm;} li {margin: 0 0 1.3mm; orphans: 2; widows: 2;}
li::marker {color: #75572e; font-weight: 600;}
table {width: 100%; border-collapse: collapse; margin: 1.5mm 0 3mm; font-size: 9.5pt;}
th,td {padding: 1.8mm 2mm; text-align: left; vertical-align: top; border-bottom: .45pt solid #c7bba9; overflow-wrap: anywhere;}
th {background: #ece3d1; font-weight: 600; color: #463726; overflow-wrap: normal;}
th:first-child {min-width: 24mm;}
thead {display: table-header-group;} tr {break-inside: avoid;}
figure {break-inside: avoid; margin: 3mm 0;}
figure img {display: block; max-width: 100%; width: auto; height: auto; max-height: 81mm; margin: 0 auto; border: .6pt solid #a89780;}
.feedback-window img {max-height: 105mm;}
figcaption {font-size: 9pt; color: #695b4a; margin-top: 1.2mm; text-align: center;}
.categories {margin: 2.5mm 0 3mm; line-height: 1.65; font-size: 9.6pt;}
.catlink {display: inline; margin-right: 3.2mm; white-space: normal;}
.mod {break-inside: avoid; border-bottom: .45pt solid #d5c9b8; padding: 1.1mm 0;}
.mod h4 {display: inline; margin: 0; font: 600 10.2pt/1.35 "Segoe UI",sans-serif;}
.mod p {font-size: 9.6pt; line-height: 1.36; margin: .65mm 0 0;}
.locale {font-size: 8pt; color: #655238; margin-left: 2.8mm; white-space: nowrap;}
`

function renderHtml(doc, mods, lang) {
  const t = translations[lang]
  const categories = translations.en.categories
  const toc = doc.chapters.map((chapter, i) => '<li><a href="#chapter-' + i + '">' + escapeHtml(chapter.title) + '</a></li>')
  toc.push('<li><a href="#catalog">' + t.catalog + '</a></li>')
  const front = `
    <div class="front">
      <div class="hero">
        <img class="panorama" alt="" src="${imageData('art/storefront/cyrodiil.webp')}">
        <div class="shade"></div>
        <img class="brand" alt="" src="${imageData('design/assets/komp-logo-white.webp')}">
      </div>
      <h1>${escapeHtml(doc.title)}</h1>
      <p class="subtitle">${inline(doc.subtitle)}</p>
      <h2>${t.contents}</h2>
      <ul class="toc">${toc.join('')}</ul>
    </div>`
  const chapters = doc.chapters.map((c, i) => `
    <article>
      <h2 id="chapter-${i}">${escapeHtml(c.title)}</h2>
      ${c.intro ? '<p class="intro">' + inline(c.intro) + '</p>' : ''}
      ${c.sections.map(sectionHtml).join('')}
    </article>`).join('')
  const groups = categories.map((cat, i) => {
    const members = mods.filter(m => m.category === cat)
    const records = members.map(m => `
      <div class="mod">
        <h4>${m.url ? `<a href="${escapeHtml(m.url)}">${escapeHtml(m.name)}</a>` : escapeHtml(m.name)}</h4>
        ${m.ruOnly ? '<span class="locale">' + t.russianOnly + '</span>' : ''}
        ${m.author ? `<p><strong>${lang === 'ru' ? 'Автор' : 'Author'}</strong> · ${escapeHtml(m.author)}</p>` : ''}
        <p>${inline(m[lang])}</p>
      </div>`).join('')
    return '<section><h3 id="category-' + i + '">' + t.categories[i] + '</h3>' + records + '</section>'
  }).join('')
  const links = t.categories.map((cat, i) => '<a class="catlink" href="#category-' + i + '">' + cat + '</a>').join(' ')
  const catalog = `
    <article>
      <h2 id="catalog">${t.catalog}</h2>
      <p>${t.catalogIntro}</p>
      <nav class="categories">${links}</nav>
      ${groups}
    </article>`
  return `<!doctype html><html lang="${lang}">
    <head><meta charset="utf-8"><title>${escapeHtml(doc.title)}</title><style>${css}</style></head>
    <body>${front}${chapters}${catalog}</body></html>`
}

async function main() {
  const chapters = JSON.parse(fs.readFileSync(path.join(__dirname, 'chapters.json'), 'utf8'))
  const mods = JSON.parse(fs.readFileSync(path.join(__dirname, 'mods.json'), 'utf8'))
  if (mods.some(m => !translations.en.categories.includes(m.category))) throw new Error('Unknown catalog category')
  const lookup = process.env.KUIPS_ROOT || path.join(workspace, 'KUIPS')
  const { chromium } = createRequire(path.join(lookup, 'package.json'))('playwright')
  const candidates = [
    process.env.CHROME_PATH,
    path.join(process.env.ProgramFiles || '', 'Google/Chrome/Application/chrome.exe'),
    path.join(process.env['ProgramFiles(x86)'] || '', 'Microsoft/Edge/Application/msedge.exe'),
  ]
  const browser = await chromium.launch({ executablePath: candidates.find(p => p && fs.existsSync(p)) })
  try {
    for (const lang of ['ru', 'en']) {
      const page = await browser.newPage()
      try {
        await page.setContent(renderHtml(chapters[lang], mods, lang), { waitUntil: 'load' })
        await page.evaluate(async () => {
          await document.fonts.ready
          await Promise.all([...document.images].map(img => img.decode()))
          for (const link of document.querySelectorAll('a[href^="#"]')) {
            if (!document.getElementById(link.hash.slice(1))) throw new Error('Missing link target ' + link.hash)
          }
        })
        const out = path.join(__dirname, 'KOMP-0.1.0-' + lang.toUpperCase() + '.pdf')
        await page.pdf({ path: out, preferCSSPageSize: true, printBackground: true, tagged: true, outline: true })
        console.log(out)
      } finally {
        await page.close()
      }
    }
  } finally {
    await browser.close()
  }
}

main().catch(error => { console.error(error); process.exitCode = 1 })
