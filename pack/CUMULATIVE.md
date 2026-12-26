# Pack releases that carry only their news

Two ways exist. **Format 3, pieces, is the current one** and needs launcher 0.5.5. Format 2 below reads for launchers 0.5.0 to 0.5.4 and describes the releases 0.4.2 to 0.4.4.

## Pack instructions in launcher 0.6.0

A release carries a text catalogue. The installer stores the selected launch instructions in the receipt. Play still works after removing the download. An old installer may omit optional switches. Use Verify and confirm repair after upgrading the launcher to recover the switches from the same catalogue.

Each profile and voice variant may include an ordered list like `"launchArguments": ["-notimeout"]`. Omit the list or use an empty array to clear earlier switches. Supply at most eight distinct switches, each a hyphen, an ASCII letter and up to 62 additional letters, digits, underscores or hyphens. No command lines or scripts. Use the existing launch field for the executable.

Complete INI and TOML files use ordinary artifacts. For mutable mod preferences supply configEdits at the catalogue root. Example for the Full edition:

```json
{
  "configEdits": [
    {
      "id": "example.quality.1",
      "edition": "full",
      "operation": "defaultIni",
      "config": "OblivionRemastered/Binaries/Win64/OBSE/Plugins/Example.ini",
      "section": "Options",
      "key": "Quality",
      "value": "2.5"
    }
  ]
}
```

- defaultIni adds a missing value. setIniOnce also replaces an existing scalar. Each ID runs once per installation history. Use a new ID only for a new migration. Uninstall leaves the preferences. Edition is full or fixed.
- Use up to 256 operations. Each ID is unique across editions and uses lowercase ASCII letters, digits, dots and hyphens, beginning with a letter or digit, up to 96 characters. Only one writer per edition, file, section and key. Never target a file also delivered as an artifact.
- Paths under OblivionRemastered/Binaries/Win64/ may name an INI directly in MSPR/config/, OBSE/Plugins/ or ue4ss/Mods/<mod>/. Use UTF-8 files up to 1 MiB. Section and key names start with an ASCII letter, digit or underscore and allow spaces, dots, colons and hyphens, up to 96 characters. Use a quoted JSON string for the scalar, with 1 to 128 ASCII letters, digits or characters from `_+.,-`. Ambiguous input aborts the transaction.
- These operations require `ini.v1` in requiredOperations. The staging tool derives it. An older reader must refuse that update. The original Quickbar keys keep their separate setBooleanOnce operation and plugin dependency.

## Format 3, pieces from any earlier release

```text
python -B -I -X utf8 pack/pieces.py stage <Krinik_Oblivion_Mod_Pack_0_4_5> <new folder> --version 0.4.5 --notes <text.md>
python -B -I -X utf8 pack/pieces.py check <new folder>
python -B -I -X utf8 pack/pieces.py needed
```

- The input is the complete pack folder, catalog.json and payload. `stage` reads the live releases, takes every file that lies there already and writes the rest, cumulative.json and `<new folder>.notes.md`. It uploads nothing.
- cumulative.json is the complete list of the version. `sources` says which files lie in which earlier release, for example `{"v0.4.0": [names], "v0.4.4": [names]}`. A file without a source lies in the release itself. The catalog always does.
- The text of the release begins with `<!-- krinik-series: 3 game:<version> sha256:<game> -->`. A launcher that does not know the number 3 skips the release and offers its own update.
- Before it offers the pack, the launcher compares every file with the release that holds it, by name, size and SHA-256. A source that is gone, a draft or incomplete means no offer, and the window names it.
- A source is an earlier public release of the same series, back to its X.Y.0. X.Y.0 itself is complete, holds all its files and has manifest.json, format 1, by `cumulative.py` without `--base`. So a new series needs nothing older, and every launcher can read its first release.
- An archive of small files is taken again while half of it is in use by the same variants. A release is named only when it saves 16 MB or more.
- **A release that others take files from must not be deleted, turned into a draft or changed.** `needed` lists who needs what. Run `check` right before a publication and after it.

# Format 2, one base, launchers 0.5.0 to 0.5.4

The launcher and pack have independent version sequences. For example, launcher-v0.5.0 can install the standalone pack v0.4.1. Only pack versions define base and patch relationships.

The staging tool writes requiredOperations from the validated catalog into both complete and cumulative manifests. Keep the staged X.Y.0 manifest as the base for future patches. The input export manifest has different bytes. The launcher checks declared operations before offering a transfer. Unknown operations block the transfer, even if a ZIP is also present. Existing standalone format 1 manifests without this field remain readable. A current cumulative release requires an explicit declaration.

The existing full export remains the reference for a clean installation. Generate the complete transport inventory with make_manifest.py in an empty staging directory. For a patch, pass the **series base** manifest as --previous to keep unchanged small files separate from new content. The first public 0.4.1 release predates this protocol and remains standalone.

Run these examples from the public repository. Use a new output directory for each run. All paths are local. Neither command publishes anything.

Before creating the delivery, cumulative.py checks that every edition, language and voice variant selects exactly one guide at KrinikOblivionModPack/Krinik_Oblivion_Mod_Pack_X.Y.Z_guide.pdf, with X.Y.Z matching the target release. Remove test-build notices from both languages and the draft marker from the final notes. Trial composition and transport manifest generation remain available before the guide is printed. The gate checks guide filenames, not PDF contents or translation quality.

```text
python -B -I pack/cumulative.py staging/0.5.0 delivery/0.5.0 --notes notes/0.5.0.md
python -B -I pack/cumulative.py staging/0.5.3 delivery/0.5.3 --base delivery/0.5.0 --notes notes/0.5.3.md
```

- A base X.Y.0 has manifest.json (format 1) and all units. Preserve its tag, manifest and assets for every dependent patch. Each X.Y.Z patch with Z greater than zero refers directly to X.Y.0. No intervening patch is needed.
- Format 2 in cumulative.json describes the complete target. The base object pins the exact tag and manifest SHA-256. Its assets array lists inherited units. Every other unit, including the current catalog, must be present in the target release. The publisher verifies the output asset bytes and reused local base bytes. Confirm the local base still matches the public inventory before any future publication.
- Use only the output folder as release assets. The generated sibling file (for example delivery/0.5.3.notes.md) contains the matching GitHub description. The series marker deliberately differs from the original full pack marker. Never copy a full release description into a patch. An old launcher could offer an unsupported update. Keep the independent launcher release visible.
- The player selects a final profile. The launcher checks its catalog, reuses local copies, verifies required transport identities and fetches missing units from their declared sources. Apply that profile once. A missing or mismatched base must be repaired upstream before retrying. Do not silently substitute another base.
- The publisher's upload volume counts every new asset across all profiles. The player's transfer counts only the required missing units, including whole ZIPs and metadata. Compare both against the reference export.
