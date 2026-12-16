<p align="center"><img src="docs/images/banner.svg" alt="AI1 Emu — All In 1 Emulator" width="100%"></p>

<p align="center"><strong>Your retro library. One place to play.</strong><br>A controller-and-touch homebrew frontend for Nintendo Switch.</p>

<p align="center"><a href="https://ai1emu-updates.freegamez.workers.dev/">Downloads</a> · <a href="#install">Install</a> · <a href="#systems">Systems</a> · <a href="CONTRIBUTING.md">Contribute</a></p>

<p align="center"><img alt="Stable channel 0.3.5" src="https://img.shields.io/badge/stable-0.3.5-2018ca"> <img alt="UI preview 0.4.0" src="https://img.shields.io/badge/UI_preview-0.4.0-e3fa3d"> <img alt="Switch homebrew" src="https://img.shields.io/badge/platform-Switch_homebrew-ed35a2"></p>

AI1 Emu brings a Home screen that picks up where you left off, a searchable library with favourites, themes you can make your own, and an in-game menu with save slots, rewind, fast forward and cheats. Gameplay works offline. Optional Windows artwork tools and in-app updates help keep your library ready to play.

## See the interface

<img src="docs/images/home.png" alt="Actual v0.5.17 Home screen from the Windows UI preview" width="100%">

<details><summary>Library, in-game menu, themes and controls</summary>

<img src="docs/images/library.png" alt="Actual v0.5.17 Library screen from the Windows UI preview" width="100%">
<img src="docs/images/game-menu.png" alt="Actual v0.5.17 in-game menu, Save state page, from the Windows UI preview" width="100%">
<img src="docs/images/game-menu-speed.png" alt="Actual v0.5.17 in-game menu, Speed page, from the Windows UI preview" width="100%">
<img src="docs/images/settings.png" alt="Actual v0.5.17 Themes settings from the Windows UI preview" width="100%">
<img src="docs/images/home-black.png" alt="Actual v0.5.17 Home screen in the Black theme from the Windows UI preview" width="100%">
<img src="docs/images/controls.png" alt="Actual v0.5.17 Controls screen from the Windows UI preview" width="100%">

</details>

These captures come from test build 0.5.17 running in the Windows preview (captured 2026-11-25 with `AI1Emu-Preview.exe --capture`), which uses the app's shared SDL2 drawing code. The library holds placeholder files named after free homebrew titles, with no cover art; play times are sample data. The preview does not emulate games: the in-game picture is generated. See the [v0.5 notes](docs/V0.5.0.md) and [known issues](docs/KNOWN-ISSUES.md).

## Download

| Channel | Download | Status |
| --- | --- | --- |
| Stable 0.3.5 | [Complete Switch package](https://ai1emu-updates.freegamez.workers.dev/releases/0.3.5/AI1-Emu-v0.3.5-Switch-Package.zip) | Existing multi-console release |
| UI preview 0.4.0 | [Complete Switch package](https://ai1emu-updates.freegamez.workers.dev/releases/0.4.0/AI1-Emu-v0.4.0-Switch-Package.zip) | Five-tab interface, compiled and host-tested, physical Switch validation pending |
| Source | [Published v0.4.0 source archive](https://ai1emu-updates.freegamez.workers.dev/source/0.4.0/AI1-Emu-v0.4.0-Corresponding-Source.tar.gz) | App, cores, notices, artwork tools and update service |

Use the complete package for a fresh installation. The standard in-app update channel remains on 0.3.5. Downloads are currently hosted on Cloudflare.

The v0.5 builds described below (latest: test build 0.5.17) are on a private test channel and are not a public release yet. See [known issues](docs/KNOWN-ISSUES.md).

## Install

Requires an original Switch or homebrew-enabled Switch Lite running Atmosphère, with Homebrew Menu available. Use full-memory application mode for the multi-console cores.

1. Download a complete package and extract it on your computer.
2. Merge its `switch` folder into the SD root. Preserve existing ROMs, saves and custom artwork.
3. Put your legally obtained, uncompressed game backups in the matching console folder under `switch/ai1emu/roms/`.
4. Launch AI1 Emu through Homebrew Menu in application mode.

```text
SD:/switch/ai1emu/
├── AI1Emu.nro
├── cores/
├── roms/
│   ├── gba/   gb/   gbc/   nes/   snes/
│   ├── genesis/   sms/   gg/
│   └── nds/   dsi/   n64/   3ds/
├── covers/
├── artwork-cache/
├── saves/
└── system/
```

The app creates console folders at startup. The package's `PC-tools` folder is for Windows. Run the self-contained DBI cover CMD with DBI's MTP responder open to prepare artwork. Cover availability varies by game and filename. Custom images go under `covers/<console>/` with the same basename as the ROM, including accents and version numbers.

## Systems

These systems have emulator integrations. Compatibility and speed depend on the game and core.

| System | Core | ROM extensions | Status / requirements |
| --- | --- | --- | --- |
| Game Boy Advance | mGBA | `.gba` | Owner-reported gameplay on an original Switch |
| Game Boy / Game Boy Color | mGBA | `.gb`, `.gbc` | Color-capable GB headers detected |
| NES | FCEUmm | `.nes` | Standard cartridge games |
| SNES | Snes9x | `.sfc`, `.smc` | Some enhancement-chip games need user-supplied data |
| Genesis / Mega Drive | Genesis Plus GX | `.md`, `.gen`, `.smd`, supported `.bin` | Cartridge systems |
| Master System / Game Gear | Genesis Plus GX | `.sms`, `.gg` | Cartridge systems |
| Nintendo DS (Switch, PC previews) | melonDS | `.nds` | Owner-reported gameplay on Switch, game-specific audio/performance issues remain. On PC the mouse is the stylus; two games booted on Windows at full speed, Linux under WSL ran below full speed ([checks](docs/DESKTOP-3DS.md)) |
| Nintendo DSi | melonDS | `.dsi`, DSi-only `.nds` | Experimental, own firmware/NAND required, states unsupported |
| Nintendo 64 (Switch, PC previews) | Mupen64Plus-Next | `.z64`, `.v64`, `.n64` | Experimental, Switch hardware performance unverified. On PC: OpenGL 3.3 graphics, arrows = analog stick, I J K L = C buttons; three games held 60 fps in a Windows test ([checks](docs/DESKTOP-3DS.md#n64-mupen64plus-next)) |
| Sega CD / Mega-CD (Switch test build, PC previews) | Genesis Plus GX | `.cue` with its `.bin` tracks, `.iso`, `.chd` in `roms/segacd/` | New, unverified: own BIOS required in `system/segacd/` (`bios_CD_U.bin`, `bios_CD_E.bin` or `bios_CD_J.bin`). Only the missing-BIOS message has been checked |
| PlayStation (Switch test build, PC previews) | PCSX ReARMed | `.cue` with its `.bin` tracks, `.chd` in `roms/ps1/`, `.pbp` | New, unverified on Switch: runs without a BIOS (HLE); own `scph5501.bin` in `system/ps1/` improves compatibility. ZL/ZR are L2/R2, so quick save/load add Minus. Checked on Windows and Linux with a self-written test program only |
| Sony PSP (PC previews, 0.5.25+; Android preview in development) | PPSSPP 1.20.4 | `.iso`, `.cso`, `.pbp` in `roms/psp/` | Experimental: OpenGL graphics, I J K L = analog stick. Checked on Windows and Linux with PPSSPP's own GPU test programs only, no game ([details](docs/DESKTOP-3DS.md#psp-ppsspp-experimental)). On Android (in development) it uses the same runner with OpenGL ES 3 and touch controls (D-pad and stick); built and installed on an Anbernic RG505 but no PSP game tried yet. Not on Switch yet |
| GameCube / Wii (PC previews, 0.5.25+) | Dolphin 2609b (bundled, unmodified) | `.iso`, `.gcm`, `.gcz`, `.ciso`, `.rvz`, `.wia`, `.wbfs`, `.wad` in `roms/gc/`, `roms/wii/` | Opens in Dolphin's own window. One GameCube game booted on Windows; Wii not tried ([details](docs/DESKTOP-3DS.md#gamecube-and-wii-dolphin-ps2-pcsx2-wii-u-cemu)) |
| Nintendo Wii U (PC previews, next preview) | Cemu 2.6 (bundled, unmodified) | `.wua`, `.wud`, `.wux`, extracted games (`code/*.rpx`) in `roms/wiiu/` | Opens in Cemu's own window. Encrypted `.wud` / `.wux` need `keys.txt` from your own console. No Wii U game has been tested ([details](docs/DESKTOP-3DS.md#gamecube-and-wii-dolphin-ps2-pcsx2-wii-u-cemu)) |
| PlayStation 2 (PC previews, 0.5.25+) | PCSX2 v2.8.2 (bundled, unmodified) | `.iso`, `.chd`, `.cso` in `roms/ps2/` | Opens in PCSX2's own window; needs a BIOS from your own PS2. No PS2 game has been tested |
| Nintendo 3DS (test build 0.5.2+) | Dekopon v3.0.0-RC1 (unmodified release) | decrypted `.3ds`, `.cci`, `.cxi`, `.zcci`, `.zcxi` | Experimental, owner-reported gameplay; uses Dekopon's own menu and returns to Homebrew Menu on quit. Games in `/switch/dekopon/roms/` are listed too. On the PC previews 3DS games open in a bundled, unmodified [Azahar](https://github.com/azahar-emu/azahar) 2127.1.1 instead; there it is no longer marked experimental: the owner reports Majora's Mask 3D runs very well on Windows, with a few stutters while starting and longer loading (an owner report, not a measured test). Play time for games in Azahar, Dolphin, PCSX2 and Cemu counts how long that app's window was open ([details](docs/DESKTOP-3DS.md)) |

PSP now runs in the PC builds through the GPU-rendering (OpenGL) runner that N64 uses; a Switch build of PPSSPP has not been made or tried yet. GameCube, Wii and PS2 are PC-only and are not planned for Switch. See [system documentation](docs/V0.3-SUPPORT.md), [N64 notes](docs/V0.3.3-N64.md) and [v0.4.0 validation](docs/V0.4.0-INTEGRATION.md) for firmware and integration details. Earlier version notes are historical records.

## Controls and saves

These are the v0.5.0 controls. Earlier releases use the v0.4 layout described in their notes.

| Action | Library control |
| --- | --- |
| Navigate | D-pad / left stick, or touch and drag |
| Play | A, or tap the selected game |
| Change tab (Home, Library, Settings) | L / R |
| Favourite | Y |
| Search | X |
| Change console | ZL / ZR |
| Change sort | − (Library) |
| Settings | + |
| Back | B (press twice on Home to close) |

| Action | In-game control |
| --- | --- |
| Open the menu (save slots, rewind, speed, cheats, display, quit) | + and − together, or tap the top-right corner |
| Quick save / quick load (Slot 1) | ZR / ZL (N64 and PS1: hold − as well) |
| Fast forward | R3 (hold or toggle) |
| Rewind | Hold L3 (not on DS or N64) |

The in-game menu's **Controls** page lists the playing console's own buttons, named by its emulator (A/B/C and Mode on Genesis, Cross/Circle/Square/Triangle on PlayStation), followed by AI1 Emu's shortcuts. On Windows and Linux the page shows key names, and adds the controller button beside each key only while a controller is plugged in. Checked on Windows with test programs for GBA, NES, SNES, Genesis and PS1; the Switch build compiles with this page but has not been looked at on a Switch.

**Sound and Display settings (in development, 0.5.29):** two new pages in Settings, all off or unchanged until you switch them on.

- **Sound:** menu sounds (short clicks made by AI1 Emu itself, no sound files) with a volume choice, and background music from your own songs. Every `.mp3` and `.wav` file in `themes/music/` plays in a shuffled order, one after another, quietly in the library, and stops while a game plays. A single `themes/music.wav` still works as before. MP3s are decoded with minimp3 (public domain, already in `vendor/genesis-plus-gx/core/sound/minimp3/`) a piece at a time, so a long playlist does not fill memory. Checked on Linux with an MP3 through SDL's file audio driver (20 seconds played without gaps); not yet heard on a device. **Music in games** (Settings → Sound, or the in-game menu's Speed page) keeps the music playing while a game runs. It is mixed into the game's own sound, so it works with the built-in emulators on Switch, Windows, Linux and Android, but not in apps that run games in their own window (Azahar on PC, Dolphin, PCSX2, Cemu). It pauses while the game menu is open and during rewind and fast forward. The in-game menu's **Song** row shows the song playing; Right or A skips to the next song and Left goes back to the previous one (checked on Linux with two MP3s). **Game / music balance** works like a party chat slider. In the middle, both play at full volume. Moving it toward Game turns the music down, toward Music turns the game down, and each end plays only one. Mixing was checked on Linux by feeding simulated 32 kHz game sound through the mixer for 12 seconds (no dropouts after the song's intro); it has not been heard in a real game yet.
- **Display:** a background of the theme colour, your own `themes/wallpaper.png`, a slideshow of the pictures in `themes/wallpapers/` (a new one every 20 seconds) or the selected game's cover. Pictures can be dimmed (Light is the shade earlier versions used) and blurred.
- **Accessibility:** larger text (two sizes), high contrast (stronger text and outlines) and reduce motion (no sliding, zooming or fading in the library).

Checked with the host tests only. Not yet looked at by eye or heard on any device.

**Restore save (in development, 0.5.29):** the in-game menu's Import save page is now **Restore save**. It lists this game's earlier saves, newest first, with the date: the copies AI1 Emu keeps when the game closes or before an import (up to 10, in `<save>.backups/`) and saves that Wi-Fi sync replaced (`saves/wifi-backups/`). A copy that matches the current save is marked as such. Choosing one restarts the game with it, after keeping the current save as another copy, so a restore can be undone. Files in the `import/` folder follow, as before. Checked with the host test only, not on a device.

**Changing buttons (in development, 0.5.29):** on the same page, press A, choose one of the console's buttons and press the button to use instead (the D-pad cancels). Picking a button that is already in use swaps the two. A, B, X, Y, L, R, ZL, ZR, + and − can be changed; the D-pad and sticks cannot. "Settings apply to" switches between this game and all games, as on the Speed and Display pages, and Reset restores the usual layout. Menus and AI1 Emu's shortcuts keep their usual buttons; if ZL or ZR is given a game button, quick save and load also need − held. It works on Switch, Windows, Linux and Android in the built-in emulators (on Android the on-screen buttons are remapped too), not in apps that run games in their own window (Azahar on PC, Dolphin, PCSX2, Cemu). So far it has only been checked with the host tests, not on a device.

**AI1 AutoTune (in development, 0.5.29):** a new **AutoTune** page in the in-game menu measures this game on this device and recommends settings. It restarts the emulator once per configuration, lets each one warm up (not measured, so first shader compiles don't count), then measures 10 seconds from the same starting point: frames per second (average, 1% low), game speed, ms per frame, hitches and memory. Modes: Max performance, Balanced, Max quality, Battery saver and Custom. It only changes a short list of settings the running emulator itself offers (N64 and PSP internal resolution, PS1 enhanced resolution where the core has it, DS 3D threads, and AI1 Emu's rewind), never clocks; nothing changes until you choose **Use recommended settings**. Tests never write saves, play time or save slots. The result is a per-game profile for this device, applied when the game starts, marked **Stale** when the emulator, AI1 Emu or the hardware changes, and backed up to the PC by home Wi-Fi sync (another device's profile never replaces this device's). An optional monitor suggests AutoTune when a game keeps running slow (or, in Adjust, turns rewind off). Not available for 3DS, the separate PC emulator apps (Azahar, Dolphin, PCSX2, Cemu), DSi, or GBA/GB on Switch (they run inside the library); the page is greyed out with the reason. Details and limits: [docs/AUTOTUNE.md](docs/AUTOTUNE.md). **Verification:** compiled and host-tested only (see [AutoTune verification](docs/AUTOTUNE.md#verification-status)); it has not been run on a Switch, PC or Android device or with any game, and no measured result exists yet.

**Game shortcuts (in development, 0.5.29):** the in-game menu's new **Shortcut** item makes a shortcut that starts this game straight away, with its box art as the icon. On Windows it goes on the desktop and in the Start menu (`AI1Emu.exe --play "<game>"`). On Linux it is a menu entry and a desktop file. On Android it asks your home screen to pin it (Android 8 or newer; the home screen app shows its own confirmation). On Switch, AI1 Emu cannot add HOME menu icons itself. It writes a small launcher NRO for the game, `/switch/ai1emu-<game>/ai1emu-<game>.nro`, plus a 256×256 `.png` icon beside it. Opened from the Homebrew Menu, it starts AI1 Emu with that game. To get a HOME menu icon, wrap that NRO with an NRO forwarder tool you already use. AI1 Emu never builds or installs forwarders, NSPs, keys or system files. A shortcut to a game that was moved or deleted opens AI1 Emu with a message instead. **Verification:** the icon files, file names and the launcher's title are host-tested (`tests/game_shortcut_test.cpp`), and a Linux menu entry was made in a test home folder. The Windows, Android and Switch shortcuts compile but have not been tried on a device.

**Players (in development, 0.5.29):** **Settings → Library → Player** switches between players 1 to 4. Each player has their own saves, save states, play time, favourites and achievements. Player 1 uses the folders AI1 Emu always used, so nothing moves when you update. Players 2 to 4 keep theirs in `profiles/player<n>/`. Settings, games, covers and cheats are shared. Home Wi-Fi sync sends each player's saves to the same player on the PC. Saves inside the separate PC emulator apps (Azahar, Dolphin, PCSX2, Cemu) are not split by player. **Verification:** host-tested only (`tests/lan_share_test.cpp`).

**Achievements (in development, 0.5.29):** **Settings → Achievements** lists 15 achievements for every console, earned from things AI1 Emu itself sees. Examples: the first game played, games on 3 or 6 consoles, an hour in one game, 10 and 50 hours in total, 7 different days, favourites, the size of your library, a screenshot, a rewind, a save state, a shortcut and a home Wi-Fi sync. Locked ones show their progress, and a toast announces new ones. Each player has their own, and an earned achievement stays earned. They never read a game's memory, so they say nothing about how far you got in a game. RetroAchievements support is a separate, later step. **Verification:** host-tested only (`tests/achievements_test.cpp`); not seen on a device yet.

DS provides side-by-side, stacked and focused layouts, bottom-screen touch and docked virtual touch. Choosing **Save and quit** writes an automatic save, and **Resume** on Home continues from it.

Normal saves, save-state slots (with pictures), cheats and per-game settings live in the app's data folder, separated by console and game. Back up `saves/` before changing cores or moving ROM paths. State compatibility across core revisions is not guaranteed.

## Build and contribute

The frontend uses C++17, SDL2, libnx and devkitA64. Emulator sources and project build adaptations are included under `vendor/`. The recorded build used devkitA64 GCC 16.1.0 and SDL2 2.28.5.

From a configured devkitPro MSYS2 environment with Switch development packages, SDL2, curl, zlib and CMake installed, set `DEVKITPRO` to your SDK installation and run

```sh
bash scripts/build-multi-switch.sh
```

The main output is `AI1Emu.nro`. Companion NROs are generated under `build/switch/cores/`. Read [collaboration notes](COLLABORATING.md) and [contribution guidance](CONTRIBUTING.md) for the frontend, Windows preview, tests and update service.

The v0.5.0 app and all five companion NROs compile with devkitA64 GCC 16.1.0, and the host checks pass (`bash scripts/run-host-tests.sh`). Gameplay on a Switch has not been verified for v0.5.0; later test builds have owner-reported gameplay (see [known issues](docs/KNOWN-ISSUES.md)). Since 0.5.1 an optional **Performance boost** (off by default) raises the CPU to 1785 MHz, Nintendo's own maximum; since 0.5.13 it also applies to 3DS through a sys-clk profile (CPU 1785 MHz, memory 1600 MHz). Nothing runs above Nintendo's clock limits.

### Linux preview

A Linux build plays GBA, GB, GBC (mGBA), NES (FCEUmm), SNES (Snes9x) and Genesis, Master System and Game Gear (Genesis Plus GX) games with the same library and in-game menu, using keyboard, mouse or game controllers. Sega CD and PlayStation discs and DS games also play in this build (see Systems), and 3DS games open in Azahar, a separate 3DS emulator bundled in the `azahar` folder; closing Azahar returns to the library ([DS and 3DS on PC](docs/DESKTOP-3DS.md)). N64 games play too (OpenGL 3.3 graphics). 0.5.25 adds PSP (PPSSPP) and opens GameCube/Wii games in a bundled Dolphin and PS2 games in a bundled PCSX2 ([details](docs/DESKTOP-3DS.md#gamecube-and-wii-dolphin-ps2-pcsx2-wii-u-cemu)). DSi is not in the Linux build. As on Switch, each emulator is a separate runner program (`source/core_runner.cpp` linked with one core), so cores with different licenses are never linked together. Package it on Linux or WSL with `sudo apt install build-essential cmake rsync libsdl2-dev libcurl4-openssl-dev` (Ubuntu) and

```sh
bash scripts/build-linux-desktop.sh
```

It writes `build/linux-desktop/AI1-Emu-v<version>-Linux-Preview-x86_64.tar.gz`; extract it and run `./ai1emu`. The current Linux download is [AI1 Emu 0.5.25](https://github.com/BigBubbaLewis/AI1-Emu-Linux/releases/tag/v0.5.25), a preview pre-release (not a stable release) adding PSP, GameCube/Wii (bundled Dolphin) and PS2 (bundled PCSX2); the app inside still shows 0.5.17. It follows [AI1 Emu 0.5.24](https://github.com/BigBubbaLewis/AI1-Emu-Linux/releases/tag/v0.5.24) (the same files as 0.5.17 Linux preview 5; each PC preview now also has its own version number, 0.5.18 to 0.5.24), which added N64; see [0.5.17 Linux preview 5](https://github.com/BigBubbaLewis/AI1-Emu-Linux/releases/tag/v0.5.17-linux-preview.5), a preview pre-release (not a stable release) in the AI1-Emu-Linux repository, adding N64 to [Linux preview 4](https://github.com/BigBubbaLewis/AI1-Emu-Linux/releases/tag/v0.5.17-linux-preview.4), which added DS and 3DS (through Azahar) to [Linux preview 3](https://github.com/BigBubbaLewis/AI1-Emu-Linux/releases/tag/v0.5.17-linux-preview.3), which added Add a game folder, covers beside games and a Controls page for each console to [Linux preview 2](https://github.com/BigBubbaLewis/AI1-Emu-Linux/releases/tag/v0.5.17-linux-preview.2), which brought PlayStation, Sega CD and the logo (the [first Linux preview](https://github.com/BigBubbaLewis/AI1-Emu-Linux/releases/tag/v0.5.17-linux-preview) remains available); it needs glibc 2.38 or newer and libcurl. Games go in `~/.local/share/ai1emu/data/roms/<console>/`, where saves and settings are kept too. In a game, Tab (or = and − together) opens the menu.

Desktop additions in the Linux build:

- **Keyboard hints**: on-screen button hints show keys (Enter, Esc, Q/E, Tab) while you use the keyboard, and controller buttons once a controller is used. Controllers are detected when plugged in.
- **Fullscreen**: F11 or `./ai1emu --fullscreen`, remembered between sessions. The mouse pointer hides while idle.
- **Portable mode**: create an empty file named `portable` next to `ai1emu` to keep all data in `userdata/` beside the app.
- **More game folders and mod folders**: in Settings → Library, **Add a game folder** opens the system's folder picker (Windows' own dialog; zenity or kdialog on Linux). Every game in the chosen folder and its subfolders is added, for example a folder of ROM hacks and translations that are complete game files. Dragging a folder onto the library window does the same. Folders are listed in `game-folders.txt` in the data folder, and F5 rescans. Covers that sit beside the games in such a folder are used automatically: `.png`, `.jpg` or Windows `.ico` icons, matched loosely by name (so `Pokemon_Black_2.ico` goes with `Pokemon - Black Version 2 (USA, Europe).nds`, and the most specific name wins); your own `covers` folder still comes first, and games without a picture get downloaded box art (host test `tests/nearby_cover_test.cpp`; on one owner folder, 31 of 38 games had a matching picture and all 31 were paired correctly). Patch files (`.ips`, `.bps`, `.ups`) are not applied. This button is in Windows preview 4 and Linux preview 3. Picking a folder by hand in the app has not been tried; a test program opened and closed the real Windows dialog and used a stand-in for zenity, and both found all four test games in nested folders.
- **Box art**: missing covers download in the background from libretro-thumbnails (see Network use). Linked pictures there are followed, and simpler names are tried when the full name has no cover; DS, 3DS, GameCube and Wii games that still have none are looked up on GameTDB by the ID inside the game file (on the PC previews this found the Minecraft: New Nintendo 3DS Edition box, which libretro-thumbnails does not have) ([details](docs/KNOWN-ISSUES.md); host test `tests/cover_names_test.cpp`).
- **Play time per console** on the About page, **theme files** (`*.theme` files in `themes/`, made with the theme editor or shared by others, appear as choices, up to four) and **automatic save backups** (the last 10 different `.sav` files are kept in `<save>.backups/` when a game closes; restoring is by copying a file back for now).
- **Drop a save file on a game (PC previews)**: open the game's pause menu and drag a save (`.sav`, `.srm`, DeSmuME `.dsv`) from another emulator or device onto the window. The current save goes to `<save>.backups/` first, then the game restarts with the new one. A short tail some emulators add after the save (mGBA's 16-byte cartridge clock on Pokémon saves) is removed; a save otherwise bigger than the game's save memory is refused with both sizes shown; a shorter one fills the start (as some emulators write 32 KB files for 64 KB GBA flash). N64 takes only a same-size RetroArch `.srm`; PSP and other games that keep saves as files, and games in Azahar, Dolphin, PCSX2 or Cemu, are not covered. A save state loaded later still brings back the save it was made with. Host test `tests/save_import_test.cpp`.
- **Performance overlay**: F3 in a game shows frames shown per second, emulation speed, milliseconds per emulated frame, CPU use and memory. GPU load is not shown because Linux has no portable source for it.
- **Crisp look**: a fifth display look that scales pixels to a whole multiple first and then smoothly to the screen, so every pixel is the same size at any window size.
- **Smoother play**: frames are timed against the audio queue, and when a core changes its sample rate mid-game (mGBA does this in Pokémon Emerald, 32768 to 65536 Hz) sound is converted to the open device's rate instead of piling up and being cut. `AI1EMU_PACING=vsync` uses vsync pacing instead.

Testing of the 0.5.17 package (built on Ubuntu 24.04 under WSL2; needs glibc 2.38 or newer), under WSLg only: the library's capture tour, each emulator running 180 frames of a small hand-written test program with the expected picture and audio samples reaching an open audio device, a host test of extra game folders, and captures of the Crisp look and the performance overlay. Owner report (2026-12-07, WSLg): opening a test program from the library, opening the in-game menu and choosing Save and quit returned to the library, and Pokémon Emerald stuttered before the pacing changes; after them, Emerald "sounds way better" (same day, WSLg).

Pokémon Emerald timing, measured with the runner's built-in statistics (`AI1EMU_TEST_FRAMES=1800`, 30 seconds from boot without input, WSLg on Windows 11, X11 video, OpenGL renderer, 60 Hz display, default settings): before the changes, 64 frames arrived more than 25 ms after the previous one and the audio queue was cleared 39 times (each an audible skip). After them, in the better of two runs, 11 late frames and no audio clears, 16.8 ms average frame gap. The other run had one 6.7-second freeze while the WSLg audio server stopped accepting sound, then 16 late frames. These are single runs on one PC under WSLg, not a benchmark. Controllers and longer play sessions have not been checked, and the package has not been tested on a physical Linux PC.

### Features on every version (in development, not in a release yet)

The Switch app, the PC previews and the Android preview share the in-game menu, so the following features are in the source for all three. Exceptions are noted.

| Feature | Switch | Windows / Linux | Android |
| --- | --- | --- | --- |
| Speed overlay (frames per second, game speed, ms per frame) | Display page | Display page or F3; also CPU and memory | Display page |
| Crisp look | Yes; the menu warns it can slow some games | Yes | Yes |
| Restore save (in-game menu; was Import save) | Files in `import/` in the data folder | Same, or drop a file on the game | System file picker or `import/` |
| Online cheat downloads | Yes | Yes (WinHTTP / libcurl) | Yes |
| Extra game folders | No (fixed SD card folders) | Settings → Library | Settings → Library (needs All files access) |
| Rewind, fast forward, quick save / load | L3, R3, ZR / ZL | Same keys and buttons | Same buttons, or the on-screen shortcut row |
| 3DS, GameCube, Wii | 3DS in Dekopon | Bundled Azahar and Dolphin | 3DS built in (Azahar's official Android core, unmodified; arm64 only; in development, no game tried yet); GameCube and Wii in the installed Dolphin app |
| PS2, Wii U | No | Bundled PCSX2 and Cemu | No |
| PSP | No (planned) | Yes | Yes (PPSSPP 1.20.4; built and installed on one device, no game tried yet) |
| Home Wi-Fi sync of games and saves | Gets them from the PC | Shares them (Settings → Library) | Gets them from the PC |
| Game shortcuts (in-game menu) | Launcher NRO for an NRO forwarder tool | Desktop and Start menu / app menu | Pinned home-screen shortcut |
| Players 1–4, achievements | Yes | Yes | Yes |
| Music and settings sync | Gets and sends them | Shares them | Gets and sends them |
| AI1 AutoTune (in development, never run on a device yet) | Built-in emulators except GBA/GB/GBC and DSi | Built-in emulators except DSi; not Azahar, Dolphin, PCSX2 or Cemu | Built-in emulators except DSi and 3DS |

Android also hides the status and navigation bars in the library and in games. On touch-only phones it shows on-screen controls for each console: a D-pad for most consoles, an analog stick plus yellow C buttons and Z for N64, and both a D-pad and a stick for PSP.

### Home Wi-Fi sync (in development; Switch: private test channel 0.5.29)

Copy your games and keep your saves the same on every device, without accounts or a server. AI1 Emu on your PC is the hub; your Switch and Android devices sync with it over your home Wi-Fi.

**Set it up once**

1. On the PC, open AI1 Emu, go to **Settings → Library** and turn on **Share games on home Wi-Fi**. If Windows Firewall asks, allow AI1 Emu on **private** networks. Sharing is off until you turn it on; the first time the PC app opens with games in its library, a tip at the bottom of the screen points to this switch (shown once).
2. On your Switch or Android device, on the same Wi-Fi, open AI1 Emu and choose **Settings → Library → Sync with your PC → Sync now**. The device shows a 6-digit code.
3. The PC asks **"Sync with Android device?"** (or Nintendo Switch) and shows the same code. If the codes match, choose **Allow**. That's it: from then on the device syncs by itself a few seconds after its library opens.

**Pairing (in development, 0.5.29).** The PC only shares with devices you allowed, so other people on the same Wi-Fi can't copy your games or saves. Each device keeps a random secret in `wifi-device.txt` and the PC keeps a fingerprint (SHA-256) of each allowed one in `wifi-paired.txt`. An automatic sync from a device that isn't allowed yet gets nothing and doesn't make the PC ask; only **Sync now** asks. On the PC, highlight **Share games on home Wi-Fi** and press **X** to forget every paired device. Sync traffic is not encrypted, so use it on your own home network. Checked with the host test (an unpaired device gets nothing, a refused one gets nothing, an allowed one syncs, forgetting works); not yet tried on a real device. Devices that synced before pairing existed need to pair once.

**What happens then**

- Games on the PC that the device doesn't have are copied into the device's `roms/<console>/` folders (a `.cue` brings its tracks). The device's library updates when they arrive.
- Saves sync **when AI1 Emu opens, before a game starts, and after a game closes**. If a save changed on one side, that side's save is copied to the other. If it changed on both, the **newer** save wins.
- A save that gets replaced is never thrown away: it is kept in `saves/wifi-backups/<date>/` on the device or PC where it was replaced. Deleting a save is not synced.
- When a save changed on both sides, the sync message says so: the newer one was kept and the other can be brought back from the game's **Restore save** page (in development, 0.5.29).
- AutoTune profiles (in development, 0.5.29) go with every sync, one way per device: each device backs its own up to the PC and gets copies of the others', and its own are never replaced by another device's. Checked with the host test only.
- **Music and settings** (in development, 0.5.29) go both ways too, unless **Settings → Library → Sync music and settings** is off on the device. Songs in `themes/music/` (`.mp3`, `.wav`) are copied to every device. Removing a song is not synced. The look, sounds and accessibility settings (theme, accent, font, corners, my theme, menu sounds, music choices, background shade and blur, text size, high contrast, reduce motion) follow the side that changed them last. Screen, controls, library and Wi-Fi choices stay on each device. Checked with the host test only.
- Each player's saves (Settings → Library → Player) go to the same player on the PC.
- Games are matched by console and file name (for example `gba/Pokemon Emerald.gba`), wherever each device keeps them, so keep the same file names on every device.
- **Settings → Library → Sync with your PC → Sync now** (Switch and Android) runs a sync right away. Highlighting that row (or the PC's switch) explains these steps and limits on screen.

**Limits**

- The PC must be on with AI1 Emu open, and on the same home Wi-Fi as the device. Away from home, everything works as before and catches up next time.
- On Android, swiping AI1 Emu away from recent apps while a game is open closes it before the after-game sync can run. The save is kept on the device and goes to the PC the next time AI1 Emu opens.
- Battery saves are synced (`.sav`, a game's save files, the PSP memory stick). **Save states are not**, because emulator versions differ between devices.
- Saves made in other emulator apps are not synced: Azahar and Dolphin on PC and Android, and Dekopon (3DS) on Switch.
- Games the device can't play are not copied: PS2 and Wii U, and GameCube and Wii on Switch.
- A device needs enough free space for each game plus 64 MB; otherwise it stops and says so.
- Anyone on the same home network who runs AI1 Emu can get the shared games while sharing is on. The PC answers only home-network addresses (10.x, 172.16–31.x, 192.168.x), never the internet. Turn sharing off on networks you don't trust.

Checked so far: host test `tests/lan_share_test.cpp` runs a PC and a device on one computer (Linux and Windows builds, on test ports 47190/47191 so it never meets a real copy of AI1 Emu sharing on the same PC) and covers pairing, finding the PC, copying games with their tracks, saves both ways with backups, newer-wins, the PSP memory stick, refused path tricks, and a quiet result when the PC is off. On real devices (15 Dec 2026, v0.5.17 development builds): a Windows 11 PC sharing over home Wi-Fi and an Anbernic RG505 (Android 12) pressing Sync now. The RG505 found the PC, downloaded the one game it was missing and uploaded its Nintendo 64 save. A save made on the PC (an NES game) was fetched automatically when the game was opened on the RG505, and the save made there went back to the PC when AI1 Emu was next opened, with the PC's older copy kept in `wifi-backups`. Checksums matched on both sides each time. Not yet tried: both sides changed, the after-game upload when a game is closed normally, and the Switch.

### Windows preview with games

The same library and emulator runners also build for 64-bit Windows 10 (1903 or later) and 11, cross-compiled with MinGW-w64 on Linux or WSL (`sudo apt install build-essential cmake rsync mingw-w64 python3`):

```sh
bash scripts/build-windows-desktop.sh
```

It writes `build/windows-desktop/AI1-Emu-v<version>-Windows-Preview-x64.zip`: extract it and run `AI1Emu.exe`. AI1 Emu and its runners are statically linked (no DLLs; the bundled Azahar in `azahar\` brings its own and needs the Microsoft Visual C++ 2015-2022 runtime that most PCs have), the runners are `cores\<core>.exe` started with `CreateProcess`, and games, saves and settings live in `data\` beside the app, so the folder is portable. Box art downloads use Windows' WinHTTP. A UTF-8 manifest lets games with accented names open. `AI1Emu.exe --play <game>` starts a game directly (also on Linux). `scripts/build-windows-preview.sh` still builds the interface-only preview without emulation.

Testing of the 0.5.17 Windows package, on one Windows 11 PC (native, not WSL): each runner ran 180 frames of the test programs with the expected picture and audio reaching an open device; the library's 17-screen capture tour passed; launching Pokémon Emerald from the library with `--play` started the emulator and returned to the library. Emerald timing (same method as above, a copy named `Pokémon Emerald.gba`, Direct3D renderer, 60 Hz display): 16.8 ms average frame gap, 21 frames later than 25 ms, no audio clears, sound sent and played at the same rate. Single run, not a benchmark. Owner play, controllers and other Windows PCs have not been checked. The current Windows download is [AI1 Emu 0.5.25](https://github.com/BigBubbaLewis/AI1-Emu-Linux/releases/tag/v0.5.25), a preview pre-release adding PSP, GameCube/Wii (bundled Dolphin) and PS2 (bundled PCSX2). It follows [AI1 Emu 0.5.24](https://github.com/BigBubbaLewis/AI1-Emu-Linux/releases/tag/v0.5.24) (the same files as 0.5.17 Windows preview 6), which added N64; see [0.5.17 Windows preview 6](https://github.com/BigBubbaLewis/AI1-Emu-Linux/releases/tag/v0.5.17-windows-preview.6), a preview pre-release (not a stable release) in the AI1-Emu-Linux repository, adding N64. [Windows preview 5](https://github.com/BigBubbaLewis/AI1-Emu-Linux/releases/tag/v0.5.17-windows-preview.5) added DS and 3DS (through Azahar). [Windows preview 4](https://github.com/BigBubbaLewis/AI1-Emu-Linux/releases/tag/v0.5.17-windows-preview.4) added Add a game folder, covers beside games and a Controls page for each console. [Windows preview 3](https://github.com/BigBubbaLewis/AI1-Emu-Linux/releases/tag/v0.5.17-windows-preview.3) added PlayStation, Sega CD and the logo to [Windows preview 2](https://github.com/BigBubbaLewis/AI1-Emu-Linux/releases/tag/v0.5.17-windows-preview.2). Preview 2 added four fixes to the [first Windows preview](https://github.com/BigBubbaLewis/AI1-Emu-Linux/releases/tag/v0.5.17-windows-preview): relative `--play` paths, closing promptly during a box-art download, the game-folders list, and a small memory leak. It was checked with the host tests and on Windows for those fixes, a box-art download and opening a game from the library.

### Switch: Emerald audio, PS1 and Sega CD (test build)

On Switch, GBA games run inside the main app (`source/main.cpp`) and other consoles in the emulator runner; both opened the audio device at the core's first sample rate and ignored later changes, so Emerald's switch to 65536 Hz made sound pile up and be cut. Both now convert sound to the device's rate (`source/audio_resample.h`, host test `tests/audio_resample_test.cpp`).

The Switch app and all six emulator programs, including the new PCSX ReARMed (PS1) runner, compile with devkitA64 GCC 16.1.0, libnx and SDL2 2.28.5 (devkitPro installed with its official Windows installer, portlibs through its package manager). **None of this has been run on a Switch yet**: the Emerald fix, PS1 and Sega CD are compiled only. On Windows and Linux the PS1 runner played a self-written test program (correct picture, 44.1 kHz sound, 599 of 600 frames shown), and Sega CD returned its missing-BIOS message; no BIOS or commercial disc was used. Disc recognition (cue sheets with hidden track files, Sega CD and PS1 headers, CHD by folder) has a host test, `tests/disc_detect_test.cpp`. The emulator runner now redraws the last picture when a core reports an unchanged frame.

Game and console testing follows the [benchmark reporting guide](docs/BENCHMARKING.md). Standardized hardware measurements have not been published yet. Reports identify the build, device, settings and measurement method.

## Credits and licensing

AI1-owned frontend and integration code uses the scoped MIT terms in [LICENSE](LICENSE). Emulator cores and third-party components retain their own terms. The full collection is not uniformly MIT licensed. Snes9x and Genesis Plus GX include noncommercial restrictions. Preserve upstream notices and review applicable terms before redistributing a package. Branding and third-party metadata have separate terms.

Thanks to the mGBA, melonDS, FCEUmm, Snes9x, Genesis Plus GX, Mupen64Plus-Next, PPSSPP, Dolphin, PCSX2, Azahar, Libretro, devkitPro, libnx, SDL2 and font communities. See [licenses](licenses/) and upstream source trees for attribution.

3DS support uses **[Dekopon](https://github.com/PalindromicBreadLoaf/dekopon)** by PalindromicBreadLoaf, based on [Azahar](https://azahar-emu.org) (the continuation of Citra), with the NXVK graphics driver (a Mesa/NVK fork). AI1 Emu distributes the unmodified v3.0.0-RC1 release binary as a separate program under GPL-2.0-or-later; its hash and source are recorded in [Dekopon-NOTICE](licenses/Dekopon-NOTICE.txt). Box art downloaded in the app comes from [libretro-thumbnails](https://github.com/libretro-thumbnails/libretro-thumbnails) (see [its notice](licenses/libretro-thumbnails-README.md)).

### Network use

Gameplay never needs the internet. When Wi-Fi is available the app contacts: the AI1 Emu update service on Cloudflare (update checks when the app opens, every 5 hours while open, and when you press the button), `raw.githubusercontent.com` (missing box art, requested by game file name), `art.gametdb.com` (only for DS, 3DS, GameCube and Wii box art that libretro-thumbnails lacks, requested by the game ID stored in the file), and the AI1 Emu cheat service (only when you search for cheats in a game). There are no accounts or analytics. Home Wi-Fi sync (off until you turn it on in the PC app) stays on your home network: the PC listens on ports 47110 (TCP) and 47111 (UDP) and answers only home-network addresses and devices you allowed (pairing), and devices look for it there. Cover and cheat requests contain the game's title or ID, and like any web request each one reveals your IP address to the service, which its hosting may log.

Supply your own legally obtained games and required firmware. Downloads exclude commercial ROMs, proprietary firmware, console keys and commercial cover collections. AI1 Emu is an independent homebrew project, unaffiliated with Nintendo or the original game publishers.

The first time AI1 Emu opens (0.5.29, in development, every platform) it shows this once, before the library: it comes with no games, BIOS files or console keys and does not help download them; play games you own, copied from your own cartridges and discs. It is checked in the host build only, not yet on a device.

**Android signing.** `scripts/build-android.sh` signs with a local test key, made once in the work folder and never committed (`*.jks` is ignored by git). Builds for other people must be signed with the project owner's release key instead, by `scripts/sign-android-release.ps1`, which asks for the key's password itself so it is never stored. Android only installs an update signed with the same key as the installed app, so the release key and its password must be backed up; a lost key means every user has to uninstall to update. Moving from a test-key build to a release-key build needs one uninstall: games and saves in the `AI1Emu` folder on the device (used when "All files access" is allowed) stay, but if AI1 Emu was using its own app folder instead, Android deletes that folder on uninstall, so copy it somewhere else first.

**Android updates (in development, 0.5.29).** **Settings → Updates → Check for updates** on Android looks for a newer AI1 Emu in two places:
- **A file on the device.** An AI1 Emu APK copied into `AI1Emu/updates/` is offered when its version code is higher than the installed app's.
- **GitHub releases.** The newest release of this repository that includes an `...Android....apk` file is offered when its version is higher. Its `SHA256SUMS.txt` must list the APK. The download is checked against that hash, and against the package name and version code, before anything happens.

The button then reads **Download** and then **Install**. Install opens Android's own installer, which asks before replacing the app and keeps the games, saves and settings. The first time, Android asks to allow AI1 Emu to install apps. Android installs only an update signed with the same key as the installed app.

No Android APK has been published in a release yet, so for now the GitHub check reports that no newer version is available.
