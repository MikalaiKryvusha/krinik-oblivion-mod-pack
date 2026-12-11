# Release discovery

The Windows client reads published releases from this repository. A stable pack uses the tag `vX.Y.Z` and exactly one line in the release body in this format:

```text
KOMP-Game: <game-version> <numeric-build> <64-hex-shipping-exe-sha256>
```

The selected game must also contain `OblivionRemastered/Content/Dev/ObvData/Data/AltarDeluxe.esp`. For file-based updates attach the contents of the build output directory `files-X.Y.Z/` as individual assets of the same release. The Conan format uses `manifest.json`, individual large files, split files and a ZIP of small files. The client checks GitHub's digest of the manifest and the digest and size of each required asset. A release carrying only `KOMP-Pack-X.Y.Z.zip` remains compatible. If both formats are present, an exact ZIP in the cache or beside the EXE supplies the local installation.

A stable launcher uses the tag `launcher-vX.Y.Z` and `KOMP-Launcher-X.Y.Z-win-x64.zip` containing one file named `KrinikOblivion_X.Y.Z.exe` using the launcher release version. The client checks the release URL and SHA-256 before replacing its executable, forwards the startup arguments and waits for a version-matched Windows UI readiness signal. Download errors, failed starts and timeouts preserve the previous version. The single-file .NET bundle contains the application runtime, UI and notices. Windows supplies WebView2 Runtime. The pack catalog, mod archives and saves are independent of the launcher update.
