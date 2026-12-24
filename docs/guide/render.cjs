'use strict'

// Builds ONE bilingual player guide: a cover with links «Русский» / «English»,
// then the Russian part, then the English part, each with its own contents,
// chapters and the mod catalog as tables (claims §10.4 and §11, 2026-12-11).
// Text lives in chapters.json and mods.json; this file only lays it out.
// Run: node docs/guide/render.cjs  →  docs/guide/Krinik_Oblivion_Mod_Pack_<version>_guide.pdf
// [TESTED: 2026-12-20 · release guide, two localized catalogues and internal links]

const fs = require('node:fs')
const path = require('node:path')
const { createRequire } = require('node:module')

const root = path.resolve(__dirname, '../..')
const workspace = path.dirname(root)
const assetCache = new Map()
const LANGS = ['ru', 'en']

// Keep the README number on each mod even when the guide groups it by author first.
const CATEGORY_KEYS = ['Interface and camera', 'Maps and travel', 'Light and weather', 'World visuals', 'Adventures', 'Combat and equipment',
  'Skills and gathering', 'Characters and armor', 'Russian language', 'Fixes and mod support']

// Only bindings retained in the current Full profile receive an accent.
const KEY_ROWS = ['QWERTYUIOP[]', 'ASDFGHJKL', 'ZXCVBNM']
const ACCENT_KEYS = new Set(['E', 'M', 'Delete', '[', ']'])

function escapeHtml(text) {
  return String(text).replace(/[&<>"']/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' })[c])
}

// Inline markdown links only: [text](https://…), [text](mailto:…) and [text](#anchor).
function inline(text) {
  const pattern = /\[([^\]]+)\]\(((?:https?:\/\/|mailto:|#)[^\s)]+)\)/g
  let html = ''
  let end = 0
  for (const match of text.matchAll(pattern)) {
    html += escapeHtml(text.slice(end, match.index))
    html += '<a href="' + escapeHtml(match[2]) + '">' + escapeHtml(match[1]) + '</a>'
    end = match.index + match[0].length
  }
  return html + escapeHtml(text.slice(end))
}

function paragraphs(text, cls) {
  const attr = cls ? ' class="' + cls + '"' : ''
  return text.split(/\n+/).map(s => '<p' + attr + '>' + inline(s) + '</p>').join('')
}

function imageData(relativePath) {
  if (!assetCache.has(relativePath)) {
    const file = path.resolve(root, relativePath)
    if (path.relative(root, file).startsWith('..')) throw new Error('Image outside the repository: ' + relativePath)
    const mime = { '.jpg': 'image/jpeg', '.jpeg': 'image/jpeg', '.webp': 'image/webp' }[path.extname(file).toLowerCase()]
    if (!mime) throw new Error('Unsupported image type: ' + relativePath)
    assetCache.set(relativePath, 'data:' + mime + ';base64,' + fs.readFileSync(file).toString('base64'))
  }
  return assetCache.get(relativePath)
}

function keyboardHtml() {
  const key = k => {
    const cls = ACCENT_KEYS.has(k) ? 'key accent' : 'key'
    return '<span class="' + cls + '">' + k + '</span>'
  }
  const rows = KEY_ROWS.map((row, i) => {
    let keys = [...row].map(key).join('')
    if (i === 0) keys += '<span class="gap"></span>' + key('Delete').replace('class="key accent"', 'class="key accent wide"')
    return '<div class="krow r' + i + '">' + keys + '</div>'
  }).join('')
  return '<div class="keyboard">' + rows + '</div>'
}

function sectionHtml(section) {
  let html = section.title ? '<h3>' + inline(section.title) + '</h3>' : ''
  if (section.body) html += paragraphs(section.body)
  if (section.steps?.length) html += '<ol>' + section.steps.map(s => '<li>' + inline(s) + '</li>').join('') + '</ol>'
  if (section.items?.length) html += '<ul class="links">' + section.items.map(s => '<li>' + inline(s) + '</li>').join('') + '</ul>'
  if (section.after) html += paragraphs(section.after)
  if (section.rows?.length) {
    const [head, ...rows] = section.rows
    html += '<table><thead><tr>' + head.map(s => '<th>' + inline(s) + '</th>').join('') + '</tr></thead><tbody>'
    html += rows.map(row => '<tr>' + row.map(s => '<td>' + inline(s) + '</td>').join('') + '</tr>').join('') + '</tbody></table>'
  }
  if (section.keyboard) {
    html += '<figure class="keys">' + keyboardHtml()
    if (section.caption) html += '<figcaption>' + inline(section.caption) + '</figcaption>'
    html += '</figure>'
  } else if (section.image) {
    const figureClass = /feedback-dialog/.test(section.image) ? ' class="feedback-window"' : /\/stealth_sheet_/.test(section.image) ? ' class="chart sheet"' : /\/(magic_sheet|staves)_/.test(section.image) ? ' class="chart half"' : /\/(stealth|difficulty)_/.test(section.image) ? ' class="chart"' : ''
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
  @top-right {content: var(--version); color: #665748; font: 8pt "Segoe UI",sans-serif;}
  @bottom-right {content: counter(page) " / " counter(pages); color: #665748; font: 8pt "Segoe UI",sans-serif;}
}
@page cover { margin: 12mm 14mm 12mm; @top-left {content: none;} @top-right {content: none;} @bottom-right {content: none;} }
* {box-sizing: border-box;}
html { -webkit-print-color-adjust: exact; print-color-adjust: exact; }
body {margin: 0; color: #32271f; font: 10.4pt/1.44 "Segoe UI", Arial, sans-serif; hyphens: auto;}
h1,h2,h3,p,figure,ol,ul {margin: 0;}
h1,h2,h3 {font-family: Georgia, "Times New Roman", serif; font-weight: normal; break-after: avoid; hyphens: none;}
h1 {font-size: 30pt; line-height: 1.07; color: #36261a; margin: 2mm 0 2mm;}
h2 {font-size: 20pt; line-height: 1.12; color: #472e20; border-top: 1pt solid #a68b60; margin: 8mm 0 3mm; padding-top: 3mm;}
h3 {font-size: 14pt; line-height: 1.2; color: #654621; margin: 5mm 0 1.7mm;}
p {margin: 0 0 2.1mm; break-inside: avoid;}
a {color: #574119; text-decoration-color: #b7a079; text-underline-offset: 2px; overflow-wrap: anywhere;}

/* Cover: the README picture with its own logo, the gold emblem, the title, two language links, the reasons to play. */
.cover {page: cover; break-after: page;}
.cover-image {display: block; width: 100%; height: auto; border: .6pt solid #a89780;}
.cover-head {display: flex; align-items: center; gap: 6mm; margin: 6mm 0 4mm;}
.cover-head img {width: 26mm; height: 26mm; flex: none;}
.cover-head h1 {font-size: 28pt; margin: 0;}
.cover-head .kicker {font: 13pt/1.3 Georgia,serif; color: #6b5131; margin-top: 1mm;}
.cover-head .version {font: 9.5pt "Segoe UI",sans-serif; color: #6b5d4c; margin-top: 1mm;}
.langs {display: flex; gap: 5mm; margin: 0 0 4mm;}
.langs a {flex: 1; display: block; text-align: center; text-decoration: none; padding: 3mm 0; font: 15pt Georgia,serif;
  color: #fff8e8; background: #6b4a22; border: 1pt solid #3e2a12; border-radius: 1.5mm;}
/* What the pack can be proud of, numbers counted from its files (owner 2026-12-23 11:55 to 11:58). */
.highlights {display: flex; margin: 0 0 4mm; border-top: 1pt solid #a68b60; border-bottom: 1pt solid #a68b60;}
.highlights div {flex: 1; padding: 2.6mm 1.5mm 2.4mm; text-align: center;}
.highlights div + div {border-left: .45pt solid #d9ccb2;}
.highlights b {display: block; font: 21pt/1.1 Georgia,serif; color: #8a5a1c; white-space: nowrap;}
.highlights span {display: block; font: 8.4pt/1.28 "Segoe UI",sans-serif; color: #463726; margin-top: .8mm;}
.highlights i {display: block; font: 7.6pt/1.25 "Segoe UI",sans-serif; color: #7d6e5b; margin-top: .6mm;}
.features {display: flex; gap: 8mm;}
.features section {flex: 1;}
.features .ftitle {font: italic 13pt/1.3 Georgia,serif; margin: 0 0 1mm; color: #654621;}
/* The guard's greeting (cover.<lang>.featuresTitle) stands on the cover only; the language parts open with their title
   (owner 2026-12-11 21:48: the greeting must not repeat on page 2). */
.feature {break-inside: avoid; margin: 0 0 1.8mm;}
.feature .fname {font: 600 10pt/1.3 "Segoe UI",sans-serif; color: #472e20; margin: 0;}
.feature p {font-size: 8.9pt; line-height: 1.34; margin: 0;}
.subtitle-small {font: 8.6pt/1.35 "Segoe UI",sans-serif; color: #6b5d4c; margin: 0 0 2mm;}

/* Each language part opens on a new page with its title and contents. */
.part {break-before: page;}
.part-head .subtitle {font: 13pt/1.4 Georgia,serif; color: #655241; margin-bottom: 3mm;}
.toc {columns: 2; column-gap: 9mm; padding: 0; margin: 0 0 4mm; list-style: none;}
.toc li {break-inside: avoid; margin: 0 0 2mm; line-height: 1.35;}
.toc a {text-decoration: none; border-bottom: .45pt solid #c0aa8a;}
.part-head h2 {margin-top: 5mm;}
.intro {font-family: Georgia,serif; font-size: 12pt; color: #5f4a38; break-after: avoid;}
ol {padding-left: 7mm; margin-bottom: 2.2mm;} li {margin: 0 0 1.3mm; orphans: 2; widows: 2;}
li::marker {color: #75572e; font-weight: 600;}
ul.links {padding-left: 6mm; margin-bottom: 2.2mm;}
/* The last words of a part stay with the text before them. */
ol + p:last-child {break-before: avoid;}
table {width: 100%; border-collapse: collapse; margin: 1.5mm 0 3mm; font-size: 9.5pt;}
th,td {padding: 1.8mm 2mm; text-align: left; vertical-align: top; border-bottom: .45pt solid #c7bba9; overflow-wrap: break-word; hyphens: auto;}
th {background: #ece3d1; font-weight: 600; color: #463726;}
thead {display: table-header-group;} tr, table:not(.mods) {break-inside: avoid;}
figure {break-inside: avoid; margin: 3mm 0;}
figure img {display: block; max-width: 100%; width: auto; height: auto; max-height: 92mm; margin: 0 auto; border: .6pt solid #a89780;}
.feedback-window img {max-height: 105mm;}
/* A chart brings its own card and frame, three of them fit on a page. */
.chart img {max-height: 68mm; border: 0;}
/* Two of them share a page. */
.chart.half img {max-height: 112mm;}
.sheet img {max-height: 184mm;}
figcaption {font-size: 9pt; color: #695b4a; margin-top: 1.2mm; text-align: center;}

/* Key map for the documented controls. */
.keyboard {display: flex; flex-direction: column; gap: 1.4mm; align-items: flex-start; margin: 0 auto; width: max-content;}
.krow {display: flex; gap: 1.4mm;} .krow.r1 {margin-left: 4mm;} .krow.r2 {margin-left: 9mm;}
.key {position: relative; width: 9.5mm; height: 8.5mm; border: .6pt solid #b9ad9a; border-radius: 1.2mm; background: #ece5d6;
  color: #8a7d6b; font: 600 9pt/8.5mm "Segoe UI",sans-serif; text-align: center;}
.key.accent {background: #a77b35; border-color: #7a5520; color: #fff8e8;}
.key.wide {width: 17mm;} .gap {width: 4mm;}

/* Keep the author group at the beginning of each language's catalogue. */
.catalog .builds col.name {width: 54mm;}
.catalog .builds col.version {width: 20mm;}
.catalog .builds col.date {width: 29mm;}
.catalog .builds td:nth-child(n+3) {white-space: nowrap; font-variant-numeric: tabular-nums;}
.catalog .builds td.name {font-size: 8.3pt;}
.catalog .builds caption {text-align: left; color: #665748; padding-bottom: 1.5mm;}
.categories {margin: 2.5mm 0 3mm; line-height: 1.65; font-size: 9.6pt;}
.catlink {display: inline;}
table.mods {font-size: 8.9pt; table-layout: fixed;}
/* The number column holds three digits on one line (owner 2026-12-11 21:04: two-digit numbers broke into two lines). */
table.mods col.n {width: 11mm;} table.mods col.name {width: 43mm;} table.mods col.author {width: 33mm;}
table.mods td.n, table.mods th.n {white-space: nowrap; text-align: right; padding-left: 1mm; padding-right: 2mm;}
table.mods td.n {color: #75572e; font-weight: 600;}
.categories .sep {color: #a68b60; margin: 0 1.2mm;}
table.mods td.name a {font-weight: 600;}
.locale {display: block; font-size: 7.6pt; color: #8a5a1c; margin-top: .6mm;}
`

function coverHtml(doc) {
  const cover = doc.cover
  const head = LANGS.map(l => cover[l].kicker).join(' · ')
  const version = LANGS.map(l => cover[l].versionWord + ' ' + doc.version).join(' · ')
  const links = LANGS.map(l => '<a href="#' + l + '" hreflang="' + l + '">' + escapeHtml(cover[l].link) + '</a>').join('')
  const highlights = cover.highlights.map(h => '<div><b>' + escapeHtml(h.number) + '</b><span lang="ru">' + escapeHtml(h.ru) +
    '</span><i lang="en">' + escapeHtml(h.en) + '</i></div>').join('')
  const columns = LANGS.map(l => {
    const c = cover[l]
    const features = c.features.map(f => '<div class="feature"><div class="fname">' + escapeHtml(f.title) + '</div><p>' + inline(f.text) + '</p></div>').join('')
    return '<section lang="' + l + '"><div class="ftitle">' + escapeHtml(c.featuresTitle) + '</div><p class="subtitle-small">' + escapeHtml(c.subtitle) + '</p>' + features + '</section>'
  }).join('')
  return `
    <div class="cover">
      <img class="cover-image" alt="Krinik Oblivion Mod Pack" src="${imageData(cover.image)}">
      <div class="cover-head">
        <img alt="" src="${imageData(cover.emblem)}">
        <div><h1>${escapeHtml(cover.title)}</h1><div class="kicker">${escapeHtml(head)}</div><div class="version">${escapeHtml(version)}</div></div>
      </div>
      <nav class="langs">${links}</nav>
      <div class="highlights">${highlights}</div>
      <div class="features">${columns}</div>
    </div>`
}

function catalogHtml(part, mods, lang) {
  const c = part.catalog
  const titles = [c.krinik, ...c.categories]
  const groups = [part.krinik, ...CATEGORY_KEYS.map(key => mods.filter(m => m.author !== 'Krinik' && m.category === key))]
  const tables = groups.map((group, i) => {
    const rows = group.map(m => {
      const number = m.number || ''
      const name = m.url ? '<a href="' + escapeHtml(m.url) + '">' + escapeHtml(m.name) + '</a>' : escapeHtml(m.name)
      const label = m.bundled ? c.bundled : m.voiceOnly ? c.russianVoice : m.ruOnly ? c.russianOnly : ''
      const mark = label ? '<span class="locale">' + escapeHtml(label) + '</span>' : ''
      if (i === 0) {
        const [version, date] = c.builds.values[m.name]
        return '<tr><td class="name">' + name + mark + '</td><td>' + inline(m[lang]) +
          '</td><td>' + escapeHtml(version) + '</td><td>' + escapeHtml(date) + '</td></tr>'
      }
      return '<tr><td class="n">' + number + '</td><td class="name">' + name + mark + '</td><td>' + escapeHtml(m.author || '') +
        '</td><td>' + inline(m[lang]) + '</td></tr>'
    }).join('')
    if (i === 0) {
      const columns = c.builds.columns.map(s => '<th>' + escapeHtml(s) + '</th>').join('')
      return '<section><h3 id="' + lang + '-cat-0">' + escapeHtml(titles[0]) +
        '</h3><table class="mods builds"><caption>' + escapeHtml(c.builds.caption) +
        '</caption><colgroup><col class="name"><col><col class="version"><col class="date"></colgroup>' +
        '<thead><tr>' + columns + '</tr></thead><tbody>' + rows + '</tbody></table></section>'
    }
    const head = '<colgroup><col class="n"><col class="name"><col class="author"><col></colgroup><thead><tr>' +
      c.columns.map((s, k) => '<th' + (k === 0 ? ' class="n"' : '') + '>' + escapeHtml(s) + '</th>').join('') + '</tr></thead>'
    return '<section><h3 id="' + lang + '-cat-' + i + '">' + escapeHtml(titles[i]) + '</h3><table class="mods">' + head + '<tbody>' + rows + '</tbody></table></section>'
  }).join('')
  // The theme links are separated by « · » (owner 2026-12-11 21:04: the row read as one run of words).
  const links = titles.map((cat, i) => '<a class="catlink" href="#' + lang + '-cat-' + i + '">' + escapeHtml(cat) + '</a>').join('<span class="sep">·</span>')
  return `
    <article class="catalog">
      <h2 id="${lang}-catalog">${escapeHtml(c.title)}</h2>
      ${paragraphs(c.intro)}
      <nav class="categories">${links}</nav>
      ${tables}
    </article>`
}

function partHtml(part, mods, lang) {
  const toc = part.chapters.map((chapter, i) => '<li><a href="#' + lang + '-ch-' + i + '">' + escapeHtml(chapter.title) + '</a></li>')
  toc.push('<li><a href="#' + lang + '-catalog">' + escapeHtml(part.catalog.title) + '</a></li>')
  const chapters = part.chapters.map((c, i) => `
    <article>
      <h2 id="${lang}-ch-${i}">${escapeHtml(c.title)}</h2>
      ${c.intro ? paragraphs(c.intro, 'intro') : ''}
      ${c.sections.map(sectionHtml).join('')}
    </article>`).join('')
  return `
    <div class="part" lang="${lang}" id="${lang}">
      <div class="part-head">
        <h1>${escapeHtml(part.title)}</h1>
        <p class="subtitle">${escapeHtml(part.subtitle)}</p>
        <h2>${escapeHtml(part.contents)}</h2>
        <ul class="toc">${toc.join('')}</ul>
      </div>
      ${chapters}
      ${catalogHtml(part, mods, lang)}
    </div>`
}

function renderHtml(doc, mods) {
  const numbered = mods.map((m, i) => ({ ...m, number: i + 1 }))
  const krinik = numbered.filter(m => m.author === 'Krinik')
  for (const component of doc.krinikComponents) {
    if (krinik.some(m => m.name === component.name) || LANGS.some(lang => !component[lang]))
      throw new Error('Duplicate or incomplete component: ' + component.name)
    krinik.push({ ...component, author: 'Krinik', bundled: true })
  }
  const parts = LANGS.map(lang => partHtml({ ...doc[lang], krinik }, numbered, lang)).join('')
  const pageCss = css.replace('var(--version)', JSON.stringify(doc.version))
  return `<!doctype html><html lang="ru">
    <head><meta charset="utf-8"><title>Krinik Oblivion Mod Pack ${escapeHtml(doc.version)}</title><style>${pageCss}</style></head>
    <body>${coverHtml(doc)}${parts}</body></html>`
}

async function main() {
  const doc = JSON.parse(fs.readFileSync(path.join(__dirname, 'chapters.json'), 'utf8'))
  const mods = JSON.parse(fs.readFileSync(path.join(__dirname, 'mods.json'), 'utf8'))
  if (mods.some(m => !CATEGORY_KEYS.includes(m.category))) throw new Error('Unknown catalog category')
  for (const lang of LANGS) {
    if (doc[lang].catalog.categories.length !== CATEGORY_KEYS.length) throw new Error('Catalog categories of ' + lang + ' do not match')
    if (mods.some(m => !m[lang])) throw new Error('A mod has no ' + lang + ' description')
  }
  const html = renderHtml(doc, mods)
  if (process.env.GUIDE_HTML) fs.writeFileSync(process.env.GUIDE_HTML, html, 'utf8')
  const lookup = process.env.KUIPS_ROOT || path.join(workspace, '..', 'KUIPS')
  const { chromium } = createRequire(path.join(lookup, 'package.json'))('playwright')
  const candidates = [
    process.env.CHROME_PATH,
    path.join(process.env.ProgramFiles || '', 'Google/Chrome/Application/chrome.exe'),
    path.join(process.env['ProgramFiles(x86)'] || '', 'Microsoft/Edge/Application/msedge.exe'),
  ]
  const browser = await chromium.launch({ executablePath: candidates.find(p => p && fs.existsSync(p)) })
  try {
    const page = await browser.newPage()
    await page.setContent(html, { waitUntil: 'load' })
    await page.evaluate(async () => {
      await document.fonts.ready
      await Promise.all([...document.images].map(img => img.decode()))
      for (const link of document.querySelectorAll('a[href^="#"]')) {
        if (!document.getElementById(link.hash.slice(1))) throw new Error('Missing link target ' + link.hash)
      }
    })
    const out = path.join(__dirname, 'Krinik_Oblivion_Mod_Pack_' + doc.version + '_guide.pdf')
    await page.pdf({ path: out, preferCSSPageSize: true, printBackground: true, tagged: true, outline: true })
    console.log(out)
  } finally {
    await browser.close()
  }
}

main().catch(error => { console.error(error); process.exitCode = 1 })
