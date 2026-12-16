# KrinikOblivionRussianLocalisation

The Full Russian edition includes Russian text for each supported active plugin. The English edition and Fixed Vanilla use their own resources.

The local pack builder selects each module independently. When a plugin is missing or disabled it supplies no overrides for that plugin. MagicLoader checks RequiresActivePlugin and, where applicable, the original JSON and load order. This happens when the language resources are generated. Manual changes to Plugins.txt alone do not regenerate existing cooked archives.

The 0.4.0 tables cover the five standalone Infinitum releases for the Arena, Fighters Guild, Mages Guild, Thieves Guild and Dark Brotherhood, plus County Bounties, Simple Bounty System, Radiant Mages Guild Dungeon Quests, Knights of the Nine — Infinitum and Radiant Knights of the Nine Dungeon Quests. Little Locations uses the separate translation by Lavallet.

The reviewed tables are inputs to the pack build. The approval manifest pins their source hashes. A full rebuild with KOMP_LOCALISATION=off produces the no-translation control in a separate directory. KOMP_PREVIEW_RU=1 selects the local review build. The game files and source archives are not edited in place.

## Literal menu entries

Modules with a `messages` table can translate complete lists of literal MessageBox arguments, including short button labels. The compiler checks the English script and every corresponding compiled argument, rebuilds their lengths and keeps the remaining instructions intact. Only single-event scripts with the tested argument layout are accepted. Missing translations, changed operands or unexpected commands stop that build.

The local Plan 96 builds are separate from approved.json. The optional trials and unreviewed translation modules are never selected by a regular build. Publication requires independent review of the strings and a fresh build of the final catalogue.
