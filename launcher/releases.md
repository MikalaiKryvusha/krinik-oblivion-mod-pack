# Release discovery

The Windows client reads published releases from this repository. A stable pack uses the tag `vX.Y.Z`, the asset `KOMP-Pack-X.Y.Z.zip` and exactly one line in the release body in this format:

```text
KOMP-Game: <game-version> <numeric-build> <64-hex-shipping-exe-sha256>
```

In the first supported edition the selected game folder must also contain `OblivionRemastered/Content/Dev/ObvData/Data/AltarDeluxe.esp`. A stable launcher uses the tag `launcher-vX.Y.Z` and the asset `KOMP-Launcher-X.Y.Z-win-x64.zip`. For both kinds the client retains the canonical GitHub asset URL, positive byte size and GitHub's SHA-256 digest. It examines all pages and orders eligible versions numerically. A malformed entry can be retried while independent valid releases remain usable. The current phase reads metadata. An existing local catalog and payload remain usable offline.
