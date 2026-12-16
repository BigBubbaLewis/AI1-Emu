# DS, 3DS, N64, PSP, GameCube, Wii, PS2 and Wii U in the Windows and Linux previews

## DS (melonDS)

DS games run in the same emulator runner as the other consoles (`source/core_runner.cpp`), linked on its own with melonDS (`vendor/melonds-libretro`, GPL-3.0) as `cores/melonds.exe` (Windows) or `cores/melonds` (Linux). The desktop build uses software rendering (`HAVE_OPENGL=0`), the render thread, no Wi-Fi and no JIT. Games go in `data/roms/nds/`. The mouse acts as the stylus on the bottom screen, the right stick moves the touch cursor with R3 as a tap, and L3 changes the screen layout. DSi is not packaged.

## N64 (Mupen64Plus-Next)

N64 games (`.z64`, `.v64`, `.n64`, in `data/roms/n64/` or any added game folder) run in the same N64 program as on Switch (`source/n64_runner.cpp` and `source/n64_video.cpp`), linked on its own with Mupen64Plus-Next (`vendor/mupen64plus-next`, GPL-2.0) as `cores/mupen64plus-next.exe` (Windows) or `cores/mupen64plus-next` (Linux). It draws with GLideN64 on OpenGL 3.3, uses the high-level RSP and the x86-64 recompiler (building it needs `nasm`), and renders at 320x240 as on Switch. The in-game menu works as on Switch (save states, fast forward, cheats; no rewind).

On a keyboard the **arrow keys tilt the analog stick** fully and **I J K L are the C buttons**; Enter/Esc are A/B, Q/E are L/R, 1 is Z and = is Start. With a controller, the left stick is the analog stick and the right stick the C buttons, and the left stick no longer doubles as the D-pad for N64.

## PSP (PPSSPP, experimental)

PSP games (`.iso` and `.cso` UMD images, `.pbp` in `data/roms/psp/`, or any added game folder; an `.iso` is recognised by its `PSP GAME` volume name) run in the N64 program built a second time with `-DAI1_PSP` and linked with the libretro build of [PPSSPP](https://github.com/hrydgard/ppsspp) 1.20.4 (GPL-2.0, commit `fa50bb1976065c4f8b1b47af227d367fe9771555`) as `cores/ppsspp.exe` (Windows) or `cores/ppsspp` (Linux). It draws with OpenGL (core profile) at the PSP's 480x272, uses PPSSPP's x86-64 recompiler, and keeps PSP saves (the memory stick) in `data/saves/psp/`. PPSSPP's own data files go in the `ppsspp/PPSSPP/` folder of the package. The in-game menu works as for N64 (save states, fast forward, Fit/Stretch screen modes; no rewind or looks).

PPSSPP is not in `vendor/`: `scripts/fetch-ppsspp.sh` clones that commit with the submodules the libretro build needs into `~/src/ppsspp` (or `$PPSSPP_SRC`), including PPSSPP's FFmpeg fork (LGPL-2.1, used for game video and audio), and builds that FFmpeg for Windows with MinGW. The build scripts compile PPSSPP with `ZSTD_DISABLE_ASM` (zstd's assembly does not link this way) and leave out a UPnP test program that has its own `main()`. On Windows the program ends with `_Exit` after everything is saved, because PPSSPP leaves objects behind whose destructors abort at exit. GPL-2.0 needs the source to be offered with the binaries: a release that includes PSP must attach the PPSSPP and FFmpeg source for that commit, as is done for Azahar.

On a keyboard the arrow keys are the D-pad and **I J K L the analog stick**; Esc is Cross, Enter Circle, Y Square, X Triangle, Q/E are L/R, = is Start and - is Select. A controller's left stick is the analog stick.

PSP is not in the Switch app yet: PPSSPP has a Switch (libnx) build option, but it has not been built or tried there, so on Switch PSP games are not listed.

## GameCube and Wii (Dolphin), PS2 (PCSX2), Wii U (Cemu)

These open in separate emulator apps bundled with the PC packages, the way 3DS opens in Azahar: AI1 Emu starts the app with the game and comes back when it closes. Meanwhile the library window shows a "Playing in ..." screen saying the game is in the app's own window and that closing that window brings you back; on Windows it also has Show and Close buttons (A / Enter brings the app's window to the front, B / Esc asks it to close, as its own close button would). Their own windows, menus and controls are used; AI1 Emu's in-game menu, save states and cheats do not apply. They are PC-only.

- **GameCube and Wii: [Dolphin](https://dolphin-emu.org) 2609b** (GPL-2.0-or-later), unmodified, in `dolphin/`. Games: `.iso`, `.gcm`, `.gcz`, `.ciso`, `.rvz`, `.wia` (GameCube) and `.iso`, `.wbfs`, `.rvz`, `.wia`, `.wad` (Wii) in `data/roms/gc/` or `data/roms/wii/`; disc images are told apart by the magic number in their header. Dolphin starts with `-b` (closes with the game) and `-u <data>/dolphin`, so its settings and memory cards stay in the data folder. The first time, AI1 Emu writes a settings file that answers Dolphin's usage-statistics question with "no" so the game starts straight away.
- **PS2: [PCSX2](https://pcsx2.net) v2.8.2** (GPL-3.0-or-later), unmodified, in `pcsx2/`. Games: `.iso`, `.chd`, `.cso` in `data/roms/ps2/` (PS1-looking discs in that folder, or discs larger than 900 MB, are PS2). It starts with `-batch`. **PCSX2 needs a BIOS dumped from your own PS2**; its setup wizard asks for it the first time. Its BIOS, settings and memory cards go in `data/pcsx2` (Windows: `portable.txt` in its folder names that folder; Linux: AI1 Emu sets `XDG_CONFIG_HOME` for it).
- **Wii U: [Cemu](https://cemu.info) 2.6** (MPL-2.0), unmodified, in `cemu/`. Games: `.wua`, `.wud`, `.wux`, or an extracted game folder (its `code/<name>.rpx` program is listed, named from `meta/meta.xml`) in `data/roms/wiiu/`. It starts with `-m <data>/cemu/mlc01 -g <game>`, so Wii U saves, installed updates and DLC stay in the data folder. On Windows its settings, `keys.txt` and graphic packs are in `cemu/portable/` (Cemu's portable mode; keep that folder when updating by hand); on Linux AI1 Emu points `XDG_CONFIG_HOME`, `XDG_DATA_HOME` and `XDG_CACHE_HOME` at `data/cemu` for it. Encrypted `.wud` / `.wux` dumps need keys from your own console in `keys.txt`; `.wua` and extracted games do not. Cemu's "Getting started" window is skipped: before the first launch AI1 Emu writes a starter `settings.xml` (Cemu shows that window only while the file is missing) with Cemu's own update check off, since AI1 Emu updates the bundled Cemu. A Cemu that already has settings is left as it is. Game folders and graphic packs can still be set in Cemu's own menus. Cemu closes with its window; stopping a game leaves it at its own game list, as with Azahar.

The packages carry these files from the official releases (put them in `$AI1EMU_APPS`, default `build/apps/`, as `dolphin-2609b/`, `pcsx2-v2.8.2/` and `cemu-2.6/`; not committed). Without them the scripts still build and print a warning, and those games show a message instead of opening.

| File | SHA-256 |
| --- | --- |
| `dolphin-2609b-x64.7z` (Windows) | `926eb7594d885b4fba8fd9807058d90618efab4b3d75d1ef297022ba14925133` |
| `dolphin-2609b-x64.AppImage` (Linux) | `0552108226dd2cdb912973cafc6d94bb68b1a7495756e2d3024fce69ff376c4d` |
| `pcsx2-v2.8.2-windows-x64-Qt.7z` | `7dfc829ca1994cc1045ac49f05e39b6cf968b72e6a374c40e05c2a2b4ac200b4` |
| `pcsx2-v2.8.2-linux-appimage-x64-Qt.AppImage` | `0c46bb6a88aa2782b10853a7b07cf3387ba99cbef2b966372cd2315b8571abea` |
| `cemu-2.6-windows-x64.zip` | `a6bcc2bc42a362d10213819948f3152fae7d47f70067f25939b51d3ddcfb0896` |
| `Cemu-2.6-x86_64.AppImage` | `0c20c4aeb800bb13d9bab9474ef45a6f8fcde6402cad9b32ac2a1bbd03186313` |
| `LICENSE.txt` (Cemu's license from its `v2.6` tag; the release zip has none) | copied to `licenses/Cemu-MPL-2.0.txt` |

On Windows the 7z and zip archives are unpacked; on Linux the AppImages' file systems are unpacked at build time, so FUSE is not needed. Each app keeps its own license files in its folder, and `licenses/Dolphin-SOURCE.txt`, `licenses/PCSX2-SOURCE.txt` and `licenses/Cemu-SOURCE.txt` name the source tag (Dolphin `2609b`, PCSX2 `v2.8.2`, Cemu `v2.6`, commit `a6fb0a48`). A release that includes them must offer that source too.


**Windows (in development, 0.5.29): 3DS plays inside AI1 Emu.** The 3DS runner (`cores\azahar.exe`, the N64 program built with `-DAI1_3DS -DAI1_SHIM_AZAHAR`, as on Android) opens Azahar's official Windows libretro core, `cores\azahar_libretro.dll`, unmodified, through `source/core_shim.cpp`. Games get AI1 Emu's in-game menu: save states, Restore save, Shortcut, AutoTune (internal resolution 1× to 3×) and music. It draws with OpenGL 4.3 (core profile) in Azahar's large-screen layout (big top screen beside the touch screen); the mouse touches the bottom screen. 3DS saves, system memory and Azahar's shader cache are in `data\saves\3ds\Azahar\` (per player, like other saves). The first time a 3DS game starts this way, the emulated SD card, system memory and cheats from the Azahar app's portable folder (`azahar\user\`) are copied there once; `azahar\user\` is only read and stays as it was. If `azahar_libretro.dll` is missing, 3DS games open in the Azahar app as below. Checked so far: on one Windows 11 PC (Intel graphics, OpenGL 4.3) a test run loaded Majora's Mask 3D for 45 seconds with a test data folder, and the one-time save copy brought over test files. The owner then played Ocarina of Time 3D this way; opening AI1 Emu's menu showed a garbled, repeated picture because Azahar leaves an OpenGL pixel-unpacking setting changed. AI1 Emu now resets those settings around its own drawing; that fix is compiled but not yet retried with a game.

Otherwise (Linux, or a Windows package without the core) 3DS games open in [Azahar](https://github.com/azahar-emu/azahar), a separate 3DS emulator (GPL-3.0), the way Dekopon is used on Switch. AI1 Emu starts Azahar with the game and comes back when Azahar is closed (the same "Playing in Azahar" screen is shown meanwhile). Stopping a game in Azahar only returns to Azahar's own game list, so the Azahar window has to be closed, and Azahar asks "Would you like to exit now?" first. Azahar's own window, menus and controls are used while it runs; AI1 Emu's in-game menu, save states and cheats do not apply. Games must be decrypted (`.3ds`, `.cci`, `.cxi`); they go in `data/roms/3ds/` or any added game folder.

The packages carry Azahar **2127.1.1** unmodified from its official GitHub release:

| File | SHA-256 |
| --- | --- |
| `azahar-windows-msvc-2127.1.1.zip` | `8112649fa70d582d3df3659991b369b50278c37782cd2881d52cc462fbad22d1` |
| `azahar-libretro-windows-x86_64-2127.1.1.zip` (the core played inside AI1 Emu) | `54837abdc6c884df35aa1c0d1e225b257e168b5c278e3fbf4dbc52e8a0bc4ecd` |
| `azahar.AppImage` (Linux x86_64) | `0338235f2391744ec4ce11b624e5d4b1ff59b344175f91d5e7d7c2c65fd59641` |
| `azahar-unified-source-2127.1.1.tar.xz` | `ec69549178fe097c26f9a9146f57585ae0134e57f9f3d7ccb2309168d2d6659e` |

To build packages with 3DS, download those files from https://github.com/azahar-emu/azahar/releases/tag/2127.1.1 into `build/azahar/` (not committed). Without them the scripts still build and print a warning, and 3DS games show a message instead of opening.

- **Windows:** the zip is unpacked to `azahar\`. An empty `azahar\user\` folder puts Azahar in portable mode, so its settings and 3DS saves stay with the app folder. Keep that folder when updating. Azahar's Windows build needs the Microsoft Visual C++ 2015-2022 runtime, which most Windows PCs already have.
- **Linux:** the AppImage's file system is unpacked to `azahar/` at build time (`unsquashfs`), so FUSE is not needed. Azahar keeps its settings in `~/.local/share/azahar-emu`.

GPL-3.0 needs the corresponding source to be offered with the binaries: each release that includes Azahar attaches `azahar-unified-source-2127.1.1.tar.xz`, and `licenses/Azahar-SOURCE.txt` in the package says where it is.

### Linux needs two system libraries for Azahar

Azahar's AppImage leaves `libjack.so.0` and `libusb-1.0.so.0` to the system, as AppImages usually do. Most desktop distributions have them; if not (on Ubuntu: `sudo apt install libjack-jackd2-0 libusb-1.0-0`), Azahar cannot start and the library shows that command instead.

## What has been checked (2026-12-13, test build 0.5.17, one PC: Intel N150, Windows 11)

These are test runs, not benchmarks. Games were the owner's own files, read in place; saves went to scratch folders.

- **DS, Windows package (native):** New Super Mario Bros. reached its game-select menu with both screens and sound (900 frames, `AI1EMU_TEST_FRAMES`, Direct3D, 60 Hz display): 8.87 ms mean emulation time per frame, 16.66 ms mean frame gap, 22 frames later than 25 ms, sound sent and played at 32768 Hz. Pokémon Platinum reached its opening scene (2400 frames; 1200 frames: 6.35 ms mean per frame, 6 late frames). The in-game menu's Controls page lists the DS buttons and, without a controller, no stick rows.
- **DS, Linux package under WSLg:** New Super Mario Bros. shows the same picture with sound, but below full speed: 17 to 31 ms mean emulation time per frame across nine 600–900 frame runs (a frame must take under 16.7 ms; the slowest ran while a build was compiling). Turning the render thread off did not help. Not tried on a physical Linux PC.
- **3DS, Windows package:** `AI1Emu.exe --play` with Pokémon Omega Ruby hid the library and started the bundled Azahar in portable mode; Azahar's log shows the title loading (program ID 000400000011C400) on the Intel OpenGL driver. After Azahar was closed, the library window came back and the game's last-played time was saved. Nobody has played a 3DS game this way yet, and the game's picture was not captured.
- **N64, Windows package (native), Intel graphics OpenGL 3.3, recompiler:** Super Mario 64, The Legend of Zelda: Ocarina of Time and Mario Kart 64 each ran 1800 frames from boot without input (`AI1EMU_TEST_FRAMES`), with the right picture and an open audio device. Super Mario 64: 60.0 fps over 30 s, 4.3 ms mean emulation time per frame. Ocarina of Time: 60.0 fps, 3.7 ms mean, 60 frame gaps longer than 25 ms (longest 49 ms), slowest frame 118 ms. Mario Kart 64: 60.0 fps, 3.3 ms mean, 23 gaps longer than 25 ms (longest 72 ms), slowest frame 87 ms. An earlier run while a Linux build was compiling reached 49.7 and 56.8 fps for those two. The Controls page lists the N64 buttons with the arrow and I J K L keys.
- **N64, Linux package under WSLg (Mesa OpenGL 4.5):** Super Mario 64 showed the same picture with the recompiler but below full speed: 52.5, 47.8 and (with the published package) 54.0 fps in three 1800-frame runs. The published Windows package ran Super Mario 64 at 60.0 fps again (900 frames, 3.4 ms mean). Not tried on a physical Linux PC.
- **3DS, Linux package:** under WSL, Azahar stopped at start-up because `libjack.so.0` is not installed there (see above). It has not run on Linux yet.
- **PSP, Windows package (native), Intel graphics OpenGL 3.3, recompiler:** PPSSPP's own GPU test programs (`pspautotests`) only, no game: `gpu/triangle` drew the same triangle as its reference picture (120 frames, about 51–55 fps over these 2-second runs, which include start-up), and `gpu/rectangles` ran; PPSSPP logged that its vertex decoder recompiler could not handle two of that test's vertex formats and fell back for them. The Controls page lists the PSP buttons with I J K L as the analog stick. Test runs end with exit code 0 (closing from the in-game menu was not tried). No PSP game was available to test.
- **PSP, Linux package under WSLg (Mesa OpenGL 4.5):** the same triangle test drew the same picture (48.4 and 54.3 fps in two 120-frame runs); WSL had no audio device.
- **GameCube, Windows package:** `AI1Emu.exe --play` with the owner's The Legend of Zelda: The Wind Waker (`.ciso`) hid the library and started the bundled Dolphin; after 60 seconds Dolphin's title bar named the game (GZLE01, JIT, Direct3D 11) and memory card folders were in `data/dolphin/GC`. The library closed normally afterwards. Nobody has played it this way yet, and Wii was not tried (no Wii game here).
- **GameCube, Linux package under WSLg:** the unpacked Dolphin AppImage ran with The Wind Waker for 60 seconds until stopped, and made its `GC` folders in the data folder given with `-u`. The library itself did not start it in this test.
- **PS2:** no PS2 game or BIOS was available. On Windows, `portable.txt` put PCSX2's folders in `data\pcsx2`; on Linux, PCSX2 started (setup wizard) and wrote its settings file in the `XDG_CONFIG_HOME` folder set for it. No PS2 game has run.
- Controllers, longer play and other PCs have not been checked.
