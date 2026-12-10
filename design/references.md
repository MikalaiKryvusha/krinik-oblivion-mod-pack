# KOMP launcher references

Nikolai approved the MVP 0.1.0 mockups on 2026-12-10 at 23:38 Minsk time. The [Stronghold sheet](flow-map-stronghold.html) is the visual reference for implementation. Installation, About and update notices use the same aged paper, fine patterned edge and dark ink. Secondary actions share their dark plate and gold trim. Preserve the panorama, the relative prominence of Play, common margins and optical alignment of icons with their labels. Inspect the complete window and enlarged details before showing a change.

The approved white KOMP mark comes from Nikolai's `Белый логотип KRINIK OBLIVION MOD PACK.png`. The launcher uses [the lossless transparent WebP](assets/komp-logo-white.webp), 1884 × 835. Its decoded RGBA pixels match the original.

## Game folder

The main screen shows the detected game version and folder as read-only text. Place the game folder field and Browse action in both the first-install and pack-settings dialogs. Design for one installed copy. Nikolai, 2026-12-10.

## Conan installed state

Before installation, show the selected game folder and version as text. After installation, omit the redundant installed-status plate. Keep a framed control for each action. The prototype follows the state rows and installed branch in Conan's KrinikConanLauncher.cs, as requested by Nikolai on 2026-12-10.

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

## Second round

- Nikolai chose `7c3b892e-279a-4472-a83e-9b32b372c121_upscayl_3x_digital-art-4x.png` for launcher 1.0.0. The four mockups use the [same 3840 × 2160 image](assets/KOMP_Wallpaper_1_v1_digitalart_4K_3840x2160.webp), exported as lossless WebP from the corresponding desktop wallpaper PNG. This replaces the sunset panorama used in the interim review.
- The wallpaper library lives in the OblivionRemastered checkout. Eight Upscayl masters retain their source pixels and are named `KOMP_Wallpaper_<1–4>_v1_<digitalart|ultrasharp>.png`. The 24 desktop exports append a size and dimensions to that stem.
- The local reference library is `OblivionRemastered/_references/launcher-ui/INDEX.md`. It contains eight actual screens across the two editions, online source links, a contact sheet, and observations about parchment, frame edges, selected rows, and composition.
- The KUIPS designs use [obsidian](assets/obsidian-plate.webp), [ivory](assets/ivory-plate.webp), and [bronze](assets/bronze-plate.webp) plates and an [engraved divider](assets/engraved-divider.webp). The built-in ImageGen tool generated one alpha sheet from an Oblivion Remastered settings crop. The four pieces were cut into individual WebP files and their alpha channels were preserved.
- The same installation state is shown in four arrangements. Stronghold puts the launcher actions on the right, Title Screen uses bottom navigation, Chronicle uses a classic parchment journal, and Imperial Seal shows both pack options on bronze plates.

### ImageGen component prompt

> Generate an original transparent raster asset sheet for KOMP, a Windows fantasy RPG mod launcher. Use the attached game settings crop only as a reference for material, restrained ornament, and contrast between its light selected row and charcoal inactive rows. Design NEW individual UI elements, with original engraving shapes and corners. No lettering, no icons that look like the game icons, no copied motifs, no patterned background. The image is a square sheet with TRUE transparent alpha, four separated, horizontally centered, completely flat front-view pieces on four isolated rows. Keep all pieces within x=12–88 percent, with clear transparent gutters between rows. Row 1 at y=17 percent: one wide dark inactive button plate, centered, approximately 5.5:1 width-to-height, very dark charcoal patinated iron, very slight mottling, thin worn silver-brown edges, subtly stepped corners, low relief. Row 2 at y=40 percent: one ivory selected action plate with the same overall proportions, warm cream stone or worn ivory enamel, fine dark chamfered edge and a restrained pale bevel, very even and clean center for dark text to be added later. Row 3 at y=64 percent: one wide empty dark bronze blackened-metal plate with faint ember-red sheen near the edges, simple bevel and narrow border, approximately 5.5:1, subtle horizontal light. Row 4 at y=84 percent: a single elegant linear antique pale-metal engraved divider, tiny central geometric lozenge with two fine openwork accents and long hairline arms, approximately 14:1 width to height. Keep each bar visually balanced, all horizontal, no perspective, no shadows outside its alpha footprint. Entire exposed canvas must be fully transparent, with no checkerboard drawn, no text, no mockup UI, no logo, no decorative backdrop.

## Selected direction

Nikolai chose the minimalist Imperial Stronghold. He directed the same placement as the Conan launcher after rejecting a version-and-About strip in the lower-right cluster. The pack number sits under its title, the launcher number in the upper-right corner, About in the lower-left and install actions in the lower-right. The mockup shows the confirmed launcher number 1.0.0 and uses pack number 0.1.0 as an example.

The About dialog shows the author's existing public email and clickable, fully written HTTPS addresses for the pack repository and the author's GitHub. The [Conan public README](https://github.com/MikalaiKryvusha/Kriniks_Conan_Exiles_Enhanced_ModPack#readme) supplies the email.

The [button](assets/stronghold-about-plate.webp) and [dialog background](assets/stronghold-about-panel.webp) were generated as one transparent sheet with ImageGen. The local Oblivion Remastered settings crop and the previous KOMP obsidian plate supplied the references. The pieces were cropped, enlarged with Upscayl UltraSharp 4× and converted to WebP using the original alpha masks. Transparent and opaque pixels were checked in both final files.

Nikolai then asked ImageGen to interpret the entire window before further layout work. The tool received the Conan launcher, the current KOMP launcher and the approved 4K splash as its three inputs for each of four variants. The local `OblivionRemastered/_references/launcher-ui/komp-imagegen-round/` library contains all originals, the comparison sheet, the exact prompts and the three source images. The generated screens show the Conan-style window controls, the lower-left About button and the three agreed installation actions. The pack and text-language choices belong in setup.

### About graphics prompt

> Create an original transparent raster UI asset sheet for the minimal KOMP fantasy game mod launcher. Use the supplied Oblivion Remastered menu crop only as inspiration for restrained pale thin borders, dark patinated surfaces and game menu atmosphere. Use the supplied original KOMP obsidian plate as a supporting reference for tone and material. This is a new artwork sheet, not a reconstruction of any specific game element. Square canvas with true transparent alpha. Produce exactly two centered pieces, on two clearly separated rows with wide fully transparent gutters and sides. TOP piece occupies about x=20–80 percent, y=12–28 percent. One small empty horizontal secondary button plate with width:height about 3.5:1. Nearly black charcoal aged iron with subtle grain, one crisp quiet pewter-beige edge, small stepped or lightly concave corners, dark matte interior with completely blank center for a label that will be added in HTML. BOTTOM piece occupies about x=12–88 percent, y=39–88 percent. One empty front-facing rectangular modal window background approximately 1.6:1. Near-black charcoal patinated metal with a faint warm brown gradient, delicate worn ivory-brown perimeter line, restrained inward corner cuts, blank dark interior mildly textured and clearly readable behind pale text. Keep the two assets visually related. Use low contrast and simple craft, like restrained dark-fantasy menu implements, never shiny gold, avoid big ornaments or strong decorative highlights. No text, no icons, no logos, no glyphs, no drawn buttons inside the modal, no placeholder bars, no painted background behind the elements, no checkerboard mockup, no drop shadow outside outlines. Both elements have flat front-facing orthographic geometry, perfectly level edges, usable alpha edges, and room around them for cropping.

## Ivory direction and notifications

Nikolai chose the top-right ImageGen reference, `02_ivory-inlay.png`. The prototype uses the exact approved 4K wallpaper. Install is the lowest primary action in the right column, and the first click opens the language and profile dialog. Setup appears above Play after installation. The announcement area starts directly below the title and keeps the panorama visible when there are no announcements.

Conan's source provides these rules:

- `KrinikConanLauncher.cs:350–368,773–787` starts the GitHub feed read after showing the window in normal mode. The reply returns to the UI thread and refreshes the screen while it is idle.
- `KrinikConanLauncher.cs:534–552` offers a pack update for an installed pack when the newest compatible release is newer and the selected folder is eligible. A launcher update is checked against the launcher version separately, while idle and outside the game-copy chooser. `KrinikConanUpdates.cs:87–92` joins pack releases to the found game by its build ID.
- `KrinikConanWidgets.cs:262–307` renders only the applicable announcement rows, pack first, and hides the panel when both are absent. `KrinikConanLauncher.cs:2188–2193` positions it on the left beneath the title. KOMP's mockup shows these combinations with prepared preview states.

The [ivory installation plate](assets/stronghold-ivory-install.webp) and [bronze window-control plate](assets/stronghold-bronze-chrome.webp) were generated as transparent raster artwork from the selected reference, cropped and processed with Upscayl UltraSharp 4×. The original alpha masks were reapplied after scaling.

### Ivory component prompt

> Create an original transparent raster UI component sheet for the selected KOMP desktop launcher design. The attached screenshot is the owner's selected KOMP 'ivory inlay' style reference. Build two NEW clean empty skins in that visual language, without rendering any wallpaper, words, letters, letters-as-icons, shadows against a colored background, or mockup layout. Use genuine transparent alpha. On a square canvas, TOP component centered at about y=23%, x=10–90%, one long horizontal primary button plate, about 5:1 aspect ratio, pale warm ivory enamel with faint paper-like fine texture, thin dark antique bronze keyline, restrained engraved corner flourishes contained within the plate. The ivory interior must be blank, even, and pale enough for dark serif typography, with precise restrained bevels and no heavy gold glare. BOTTOM component centered about y=69%, x=18–82%, one blank horizontal dark button plate, about 4:1 aspect ratio, near-black bronze with a fine softly aged gold edge and precisely cut octagonal corners, in the same design language as the window controls in the reference. This piece is used for small controls and secondary actions and needs a modest shallow bevel. Keep both pieces horizontally level and front-view, leave totally clear alpha gutters around and between components. No drop shadows outside silhouettes, no black backdrop, no grid, no writing. Allow cropping into independent components.

## Close-up visual review

The owner caught a stretched side ornament, a jagged dark button edge, a misaligned language arrow and a flat close control after the previous full-board review. The Ivory layout now uses a dedicated near-square panel with fixed corner slices and straight rails. The bronze controls and secondary action use complete skins at their native proportions. The window and dialog close controls share the same skin, with their glyphs centred independently of the text baseline.

Before showing a revised screen, inspect the browser frame at normal size and compare close-up crops of the window controls, dialog corners and button edges with the selected reference. Check glyph centring, intact bevels, straight rails and readable labels. The initial and final 3× crops and the comparison are in KUMM `.work/komp-ivory-polish/`. The five new cutouts were processed with Upscayl UltraSharp 4× and the source alpha mask restored.

### Window controls and secondary action

> Create a production-ready ORIGINAL raster UI frame sprite sheet on a genuine transparent square canvas for the owner's KOMP fantasy launcher. Use the supplied selected corner crop as the exact visual reference for the proportions, restrained dimensional layers, crisp gold-to-bronze rim, softly dark inner face, and small clipped 45-degree corners. Use the actions crop as the reference for the dark secondary button. Generate FOUR independent blank rectangular dark plates, each on one separate horizontal row, strictly front-on with clear spatial separation and transparent padding. Row 1 at y=16%, centered, a compact 1.25:1 dark window control with a rich thin metallic bevel, designed for the close/minimize glyphs. Row 2 at y=37%, centered, a 2.2:1 dark language control with the same edge and surface, designed for a short label and chevron. Row 3 at y=58%, centered, a 4.1:1 slim dark version tag, quieter thinner antique metal rim, same cut-corner geometry, low relief. Row 4 at y=81%, centered, a 3.65:1 dark secondary action button about text size, same bevel without oversized ornaments. Each piece must have straight side rails of constant thickness, corner cuts contained in a small corner, tasteful fine texture only within the fill and genuinely clean transparent outside edges. All four faces are completely blank. Do not draw any letters, glyphs, icons, UI labels, colored background, projected shadows, blur, white fringes, highlights beyond the silhouette, or checkerboard. Four complete isolated original assets.

### Ivory modal panel

> Create ONE original transparent, near-square ivory MODAL WINDOW PANEL asset for the KOMP launcher, specifically designed for a tall installation dialog. Image 1 shows the owner's chosen ivory material and elegant small antique bronze edge. Image 2 gives the correct proportions and construction of a dedicated modal panel. Fill the canvas with one centered, front-on near-square rectangle with width-to-height ratio about 1.18:1 and a generous empty transparent margin all around. Build a blank matte warm light ivory or fine parchment interior for readable dark text. Give it a thin straight, layered bronze and very light ivory edge with small clipped or gently rounded corners, and at most a tiny restrained engraved inlay entirely within each corner. Keep each side rail absolutely straight, uniform and clean for its full length. Avoid long curved tendrils, teardrops, parallel rails curling into the center, ornamental projections down the sides, shadows outside the alpha silhouette, pale edge halos or exaggerated contrast. Compact handsome game launcher panel, carefully crafted, subtle physical bevel. Do not draw any title, markings, lettering, buttons, symbols, settings, wallpaper or checkerboard. Fully transparent outside the one centered modal surface, opaque softly textured ivory inside.

### Wallpaper prompt

```text
Create a single 4K cinematic environment illustration for Krinik Oblivion Mod Pack. It will be used as both a desktop wallpaper and the fullscreen launcher splash. Render a 16:9 landscape at 3840 × 2160.

REFERENCE IMAGES
Use Image 1, the map of Cyrodiil, for the relative positions of the cities, Lake Rumare, and the northern mountains. Use Images 2 and 3 to understand the Imperial City's round footprint, concentric walls, and central tower. Use Image 4 for the landscape scale, blue-green atmospheric depth, and weathered stone. Compose a new aerial view from those references.

CAMERA AND GEOGRAPHY
Place the camera high in the air due south of Lake Rumare, facing due north with a downward tilt of about 35 degrees. Use a wide, natural perspective and keep the horizon level. West is on the left and east is on the right. The frame should encompass northern Cyrodiil in a single view, from the near lake shore in the foreground to the snow-covered Jerall Mountains across the far horizon. Keep the sky to roughly the upper fifth of the frame so there is room to see the terrain and settlements.

COMPOSITION
- Center: the Imperial City sits on a broad island in Lake Rumare. Its complete circular outline, the surrounding water, and the stone bridges are visible from above. Center the city on the horizontal axis and place its footprint just below the middle of the image.
- Left, northwest of the capital: Chorrol appears as a compact fortified town on a wooded rise in the Colovian Highlands. Give it a distinct stone keep and a cluster of warm, muted rooftops.
- Right, northeast of the capital: Cheydinhal stands in the greener foothills. Show it as a separate walled town with dark, steep roofs, among trees and rolling slopes.
- Far north: Bruma sits at the foot of the snowy Jerall Mountains. Keep its silhouette visible just to one side of the tower's line so the capital does not hide it. Its dark timber roofs and stone walls should read against the pale slopes.

The Imperial City dominates the panorama. The three outlying towns are smaller with distance, yet still identifiable as real settlements. Trace a few pale roads through the forests and fields to connect them visually.

THE IMPERIAL CITY
Build the silhouette around pale, weathered limestone, layered circular defenses, and radial wards converging on the palace precinct. Above the inner ring, raise the White-Gold Tower as one tall, slender shaft rising from a broad stone base and ending in a restrained crenellated crown. Keep shorter buildings and towers subordinate to it. Leave enough distance above the tower and around the island that the city feels monumental and the full composition remains intact.

LIGHTING AND FINISH
Give northern Cyrodiil the grounded, richly textured atmosphere of Oblivion Remastered. Use cool blue water, deep green woodland, patches of grassland, and snow along the northern ridges. Let soft late-afternoon light catch the pale stone and upper roofs of the capital while cloud shadows add depth across the valley. Keep haze strongest beyond Bruma so the three outer towns remain readable. Preserve low-contrast stretches of water, forest, or sky near the outer corners for launcher controls. Deliver the artwork edge to edge, without lettering, logos, map labels, borders, a watermark, or any interface drawn into the image.
```

The owner approved the progress state on the same KUIPS sheet on 2026-12-11 at 01:03 Minsk time. On installation the setup dialog closes. Download and installation progress occupy the main canvas in place of the action rail.
