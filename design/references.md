# KOMP launcher references

## What we observed

| Reference | What we carry into KOMP |
|---|---|
| Local December 7 captures of the Remastered title screen and Russian interface settings. The KUMM fixture holds `01_menu.jpg` and `02_ab_noML.jpg`. | Art set behind darkened controls, a serif section heading, one luminous selected row, restrained rules and warm ivory text. |
| [Remastered inventory, MeriStation](https://en.as.com/meristation/news/the-best-oblivion-remastered-builds-races-birthsign-and-classes-n/) | Give a detailed panel a calm background and render the illustration in a separate visual region. |
| [World and local maps, PC Gamer](https://www.pcgamer.com/games/the-elder-scrolls/it-took-us-embarrassingly-long-to-realize-that-oblivion-remastered-still-has-a-local-map-for-when-you-get-lost-in-dungeons/) | Use a warm paper palette, clear section headings and plainly labeled selections. |
| Owner-provided mod previews in chat, especially M To Close Map and the world-map choices. | A text label should carry the action even when the frame uses imagery. |
| Local Conan launcher KUIPS sheet and its first-install notes. | Keep the local game state, selected profile, language and main action visible in the same frame. |

Game screenshots were inspected as references. The prototype frames use original artwork and launcher components.

## First round, declined

On 2026-12-10 Nikolai declined all four directions because their visual language did not match Oblivion Remastered.

The four directions share an initial state. The local game was found and the player is choosing a pack and language. The mockup controls let the player change those choices on the source page.

| Variant | Composition |
|---|---|
| Архив | Cream installation area with bordered profile entries and an inset illustration. |
| Дозор | Dark full-window landscape and a clear, left-hand setup panel. |
| Атлас | Permanent illustrated sidebar and an installation area on a muted green-ivory surface. |
| Багряная печать | Dark stacked sections, a wide landscape band and a burgundy action bar. |

The [landscape](assets/hill-city.webp) was created with the built-in ImageGen tool.

> Create one original widescreen 16:9 photoreal fantasy landscape background asset for the KOMP Windows game mod launcher prototype. A medieval imperial hilltop city and slender towers of warm ivory limestone, mist over a blue-green river valley, forest of dark cypresses and green hills with a single winding road, soft rose-gold dusk light on the skyline. A tranquil travel landscape, fine photographic detail, atmospheric distance, restrained mellow natural colors; original fictional place and original composition. The main city and tallest distinctive towers should be in the RIGHT HALF, clustered around 69–78% width, and the LEFT THIRD contains mostly low-contrast dark trees and cool mist for contrast with UI text overlays. Horizon slightly above the middle. Sharp foreground on right, broad sky with subtle dramatic clouds, earth and moss rather than neon. Full-bleed illustration only, no UI elements, lettering, emblems, map, graphical border, symbols or watermark. The launcher will crop it into portrait or landscape panels.

## Current direction

- The published Conan launcher 0.9.0 image and the 0.9.1 KUIPS installed frame were inspected visually after the first KOMP round. Both show artwork across the whole window and put the primary action and secondary buttons over that artwork.
- The same image will serve as the KOMP launcher splash and a desktop wallpaper. Use the owner's map and three Imperial City references from 2026-12-10 for the geography and silhouette.
- For textured UI assets, inspect relevant Oblivion Remastered screens first. Give ImageGen the visual references and an explicit text prompt. Generate original assets on a transparent background, then crop them into individual components for the mockup. Use vectors where exact contours or masks are useful.
- If an element's raster resolution is too low, use Upscayl with the UltraSharp model per Nikolai's instruction. Inspect the result at the intended size, including the alpha edge and surface detail.

### Wallpaper prompt

> Создай оригинальную кинематографическую панораму северного Сиродила для Krinik Oblivion Mod Pack. Она будет обоями рабочего стола и полноэкранной заставкой лаунчера. Формат 16:9, 3840 × 2160. Возьми взаимное расположение городов из приложенной карты, а силуэт столицы из остальных референсов.
>
> Камера высоко над Сиродилом к югу от озера Румар и смотрит строго на север, под наклоном вниз. Запад находится слева, восток справа. Покажи весь северный Сиродил от берегов озера до снежной гряды Джерол. В кадре должны быть видны сами города, дороги между ними и рельеф, который их разделяет.
>
> В центре композиции возвышается Имперский город. Покажи его на острове посреди озера Румар, с круглым поясом светлых крепостных стен, радиальными кварталами и каменными мостами. Высокая стройная Башня Белого Золота поднимается над городом и остаётся главным силуэтом кадра. Слева в глубине виден Коррол (Chorrol) среди лесистых западных холмов. Справа в глубине виден Чейдинхол (Cheydinhal) у восточных предгорий. В верхней части кадра, за Имперским городом, различима Брума (Bruma) у подножия снежных гор.
>
> Мягкий свет позднего дня подчёркивает светлый камень столицы. Лес и луга остаются глубокими зелёными, вода холодной синей, дальние горы уходят в лёгкую дымку. Все четыре города различимы по очертаниям. Оставь над башней запас неба, а по внешним краям кадра сохрани спокойные участки пейзажа для элементов лаунчера. Чистая иллюстрация без надписей, логотипов, меток карты, рамок и интерфейса.
