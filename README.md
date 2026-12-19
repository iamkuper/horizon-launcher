# Horizon

A custom launcher for PlayStation Vita with a unified library, a homebrew store, and background package management.

## Features

- Browse installed Vita, PSP, PSOne, homebrew, and application titles.
- View icons, descriptions, versions, play time, and trophy counts when available.
- Browse and search Horizon Store, with package downloads and installations from the launcher.
- Check for supported application updates and manage automatic downloads and installations.
- Install local VPK packages from `ux0:vpk/` and `ux0:data/psvitaalive/downloads/`.
- Transfer files through the built-in FTP server or a web browser.
- Optional plugins: an in-game menu on the PS button, return to Horizon after a game, downloads while playing, start with the console, adaptive clock speeds, and airplane mode in games.
- Configure language, display, power, network, and library settings.

## Screenshots

| Library | Horizon Store |
| --- | --- |
| ![Library](docs/screenshots/library.png) | ![Horizon Store](docs/screenshots/store.png) |
| Store shortcut | Background download |
| ![Store shortcut](docs/screenshots/home.png) | ![Background download](docs/screenshots/download.png) |

## Install

Download `Horizon.vpk` from the [latest release](https://github.com/iamkuper/horizon-launcher/releases/latest) and install it on a homebrew-enabled PS Vita with VitaShell. Later updates are installed from Settings > System > Horizon version. `HorizonUpdater.zip` in the release is downloaded by Horizon itself, you do not need to install it.

## Plugins

Horizon works without plugins. On first start it offers to install its own, and you can install or remove them later in Settings > System > Horizon plugins. The console has to restart after each change.

| Plugin | Section in `config.txt` | Purpose |
| --- | --- | --- |
| `horizon-cover.skprx` | `*KERNEL` | Draws the in-game menu, hides LiveArea during transitions, and controls clock speeds in games |
| `horizon-return.suprx` | `*main` | Returns to Horizon after a game, starts Horizon with the console, and turns Wi-Fi off in games |
| `horizon-download.suprx` | `*main` | Continues Horizon downloads while a game is running |

The files are copied to `ur0:tai/`, and the active taiHEN config (`ux0:tai/config.txt`, or `ur0:tai/config.txt` if the first one does not exist) is updated. The previous version is kept next to it as `config.before-horizon.txt`. Other plugins are left as they are, except return-to-launcher, which does the same job: its lines are commented out, and restored when you remove the Horizon plugins.

Start with the console is off by default. Turn it on in Settings > System.

### Clock speeds in games

Settings > Power & Brightness > Adaptive clock in games. You can also change it in the in-game menu.

| Value | What it does |
| --- | --- |
| Off | The game keeps its own clock speeds |
| Target 60 FPS (default) | Limits the game to 60 FPS and picks the lowest clock that holds it, from 111 to 500 MHz |
| Target 30 FPS | The same for 30 FPS |
| Always 500 MHz | Overclock. The GPU and bus are raised too |
| Always 444 MHz | The highest standard clock |

In the target FPS modes the CPU and GPU clocks are chosen separately. The CPU goes above 333 MHz only while one core is almost fully loaded or all three game cores are busy. If a game stays slow with free cores, a higher clock would not help it. You can still force 444 or 500 MHz and compare. The in-game menu shows the average CPU clock and the load of each core.

500 MHz is above the standard limit of the console. It uses more battery and produces more heat. Turn off other overclocking plugins such as Lolita500 or PSVshell profiles, otherwise they will compete for the clock.

### Wi-Fi in games

Settings > Network > Wi-Fi in games. The default is Airplane mode: Wi-Fi and Bluetooth are off while a game started from Horizon is running, and come back after it. Choose **Wi-Fi on** for online games.

Bluetooth stays on if a headset or controller is connected, and always on PS TV. The network also stays on while Horizon has unfinished downloads. Applications such as VitaShell are not affected. If airplane mode is left on after a failure, turn it off in the system settings.

### If the console does not start

1. Hold the power button until the console turns off.
2. Turn it on and hold **SELECT** until LiveArea appears, then for about five more seconds. Horizon Return and Horizon Download stay off until the next restart. All other plugins, including the SD2Vita driver, work as usual.
3. Open Horizon and turn off Start with the console, or remove the plugins in Settings > System.

If that does not help, hold **L** while turning the console on. This disables all taiHEN plugins. With SD2Vita your card will not be available in this mode, so you may see another memory card without Horizon. Open VitaShell and delete the three `horizon-` lines from `config.txt`, or restore `config.before-horizon.txt`, then restart without holding any buttons.

If a start with the console does not finish, Horizon Return skips the next one and Horizon turns the setting off.

To keep a plugin off without removing it, create an empty file `ux0:data/Horizon/return.off` or `ux0:data/Horizon/download.off`.

Logs are off by default. To collect them for a bug report, create an empty file `ux0:data/Horizon/log.enable` and restart the console. Logs appear in `ux0:data/Horizon/` and `ux0:data/vitalaun/`.

Remove the plugins in Settings before deleting Horizon, because deleting the application does not remove them.

## Build for PS Vita

A VitaSDK toolchain, CMake, Git, and Python 3 are required. The build script expects VitaSDK at `../prototype/third_party/vita/vitasdk` relative to the repository. Adjust `VITASDK` in `build_vita.sh` if your installation is elsewhere. The script downloads a pinned SDL2 revision for the native GXM renderer.

```bash
./build_vita.sh
```

The script also builds the plugins and puts them into both packages. The resulting package is `build_vita/launcher.vpk`. Install it on a homebrew-enabled PS Vita using VitaShell. The package requests extended permissions to access installed applications.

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
| Main page | PS (with plugins) | Home |
| In-game menu | PS in a game started from Horizon (with plugins) | — |

## FTP

When a network connection is available, Horizon starts its FTP server on port `1337`. The console IP appears below the profile name. The server accepts connections without authentication, so use it on a trusted local network.

## Project layout

- `src/` — launcher source and modules
- `plugin/` — taiHEN plugins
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
