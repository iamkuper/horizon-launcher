# Horizon

A custom launcher for PlayStation Vita with a unified library, a homebrew store, and background package management.

## Features

- Browse installed Vita, PSP, PSOne, homebrew, and application titles.
- View icons, descriptions, versions, play time, and trophy counts when available.
- Browse and search Horizon Store, with package downloads and installations from the launcher.
- Check for supported application updates and manage automatic downloads and installations.
- Install local VPK packages from `ux0:vpk/` and `ux0:data/psvitaalive/downloads/`.
- Transfer files through the built-in FTP server.
- Configure language, display, power, network, and library settings.

## Screenshots

| Library | Horizon Store |
| --- | --- |
| ![Library](docs/screenshots/library.png) | ![Horizon Store](docs/screenshots/store.png) |
| Store shortcut | Background download |
| ![Store shortcut](docs/screenshots/home.png) | ![Background download](docs/screenshots/download.png) |

## Build for PS Vita

A VitaSDK toolchain, CMake, Git, and Python 3 are required. The build script expects VitaSDK at `../prototype/third_party/vita/vitasdk` relative to the repository. Adjust `VITASDK` in `build_vita.sh` if your installation is elsewhere. The script downloads a pinned SDL2 revision for the native GXM renderer.

```bash
./build_vita.sh
```

The resulting package is `build_vita/launcher.vpk`. Install it on a homebrew-enabled PS Vita using VitaShell. The package requests extended permissions to access installed applications.

## Run on macOS

Install SDL2 and the other libraries required by `build_mac.sh`, then run

```bash
./build_mac.sh
./build/vita_launcher
```

To preview the local sample library

```bash
./build/vita_launcher --library testdata/mac-library --settings testdata/mac-settings.txt
```

The macOS build is intended for interface testing. It cannot launch Vita applications.

## Controls

| Action | PS Vita | macOS |
| --- | --- | --- |
| Navigate | D-pad / left stick | Arrow keys |
| Open / confirm | Cross | Enter |
| Change category | L / R | Q / E |
| Configure title | Square | C |
| Settings | START | S |
| Search store | Triangle | Keyboard input |
| Back | Circle | Esc |

## FTP

When a network connection is available, Horizon starts its FTP server on port `1337`. The console IP appears below the profile name. The server accepts connections without authentication, so use it on a trusted local network.

## Project layout

- `src/` — launcher source and modules
- `assets/` — interface graphics and fonts
- `data/` — bundled catalogs and third-party notices
- `third_party/` — vendored dependencies
- `tools/` — catalog generation and benchmarks
- `tests/` — smoke tests

## License and credits

Horizon is distributed under the [GNU General Public License v3.0](LICENSE). Third-party components and catalog data retain their respective licenses. See the notices in `data/`, `src/`, and `third_party/`.

Catalog data is derived from [VitaDB](https://github.com/VitaSmith/VitaDB), [PSVitaAlive](https://github.com/VegettoSan/PSVitaAlive), and Wikidata. FTP support uses [libftpvita](https://github.com/xerpi/libftpvita). Attribution and modification details are included in the repository notices.

## Thanks

Horizon builds on the work of these projects and their contributors.

| Project | Authors / contributors | Package or source |
| --- | --- | --- |
| [SDL2](https://github.com/libsdl-org/SDL) | SDL contributors | [2.32.8 release](https://github.com/libsdl-org/SDL/releases/tag/release-2.32.8) |
| [VitaSDK](https://github.com/vitasdk) | VitaSDK contributors | [Toolchain](https://github.com/vitasdk/vita-toolchain) |
| [libftpvita](https://github.com/xerpi/libftpvita) | Sergi Granell (xerpi) | [Source](https://github.com/xerpi/libftpvita) |
| [stb_image](https://github.com/nothings/stb) | Sean Barrett and contributors | [Header](https://github.com/nothings/stb/blob/master/stb_image.h) |
| [curl](https://github.com/curl/curl) | Daniel Stenberg and contributors | [Releases](https://github.com/curl/curl/releases) |
| [Mbed TLS](https://github.com/Mbed-TLS/mbedtls) | Mbed TLS contributors | [Releases](https://github.com/Mbed-TLS/mbedtls/releases) |
| [zlib](https://github.com/madler/zlib) | Jean-loup Gailly and Mark Adler | [Releases](https://github.com/madler/zlib/releases) |
| [Zstandard](https://github.com/facebook/zstd) | Meta and contributors | [Releases](https://github.com/facebook/zstd/releases) |
| [SQLite](https://github.com/sqlite/sqlite) | SQLite authors | [Source](https://github.com/sqlite/sqlite) |
| [Open Sans](https://github.com/googlefonts/opensans) | Open Sans Project Authors | [Font source](https://github.com/googlefonts/opensans) |
| [VitaDB Downloader](https://github.com/Rinnegatamante/VitaDB-Downloader) | Rinnegatamante and contributors | [Source](https://github.com/Rinnegatamante/VitaDB-Downloader) |
| [VitaShell](https://github.com/TheOfficialFloW/VitaShell) | TheOfficialFloW and contributors | [Source](https://github.com/TheOfficialFloW/VitaShell) |
| [SHA-1 implementation](https://github.com/B-Con/crypto-algorithms) | Brad Conte | [Source](https://github.com/B-Con/crypto-algorithms/blob/master/sha1.c) |
| [VitaDB](https://github.com/VitaSmith/VitaDB) | VitaDB contributors | [Catalog](https://github.com/VitaSmith/VitaDB) |
| [PSVitaAlive](https://github.com/VegettoSan/PSVitaAlive) | VegettoSan and contributors | [Catalog](https://github.com/VegettoSan/PSVitaAlive) |

Catalog data also uses [Wikidata](https://www.wikidata.org/). See the individual license and attribution notices for details.

## Author

iamkuper
