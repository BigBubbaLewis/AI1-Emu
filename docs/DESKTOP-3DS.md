# DS, 3DS and N64 in the Windows and Linux previews

## DS (melonDS)

DS games run in the same emulator runner as the other consoles (`source/core_runner.cpp`), linked on its own with melonDS (`vendor/melonds-libretro`, GPL-3.0) as `cores/melonds.exe` (Windows) or `cores/melonds` (Linux). The desktop build uses software rendering (`HAVE_OPENGL=0`), the render thread, no Wi-Fi and no JIT. Games go in `data/roms/nds/`. The mouse acts as the stylus on the bottom screen, the right stick moves the touch cursor with R3 as a tap, and L3 changes the screen layout. DSi is not packaged.

## N64 (Mupen64Plus-Next)

N64 games (`.z64`, `.v64`, `.n64`, in `data/roms/n64/` or any added game folder) run in the same N64 program as on Switch (`source/n64_runner.cpp` and `source/n64_video.cpp`), linked on its own with Mupen64Plus-Next (`vendor/mupen64plus-next`, GPL-2.0) as `cores/mupen64plus-next.exe` (Windows) or `cores/mupen64plus-next` (Linux). It draws with GLideN64 on OpenGL 3.3, uses the high-level RSP and the x86-64 recompiler (building it needs `nasm`), and renders at 320x240 as on Switch. The in-game menu works as on Switch (save states, fast forward, cheats; no rewind).

On a keyboard the **arrow keys tilt the analog stick** fully and **I J K L are the C buttons**; Enter/Esc are A/B, Q/E are L/R, 1 is Z and = is Start. With a controller, the left stick is the analog stick and the right stick the C buttons, and the left stick no longer doubles as the D-pad for N64.


3DS games open in [Azahar](https://github.com/azahar-emu/azahar), a separate 3DS emulator (GPL-3.0), the way Dekopon is used on Switch. AI1 Emu hides its library, starts Azahar with the game, and comes back when Azahar is closed. Azahar's own window, menus and controls are used while it runs; AI1 Emu's in-game menu, save states and cheats do not apply. Games must be decrypted (`.3ds`, `.cci`, `.cxi`); they go in `data/roms/3ds/` or any added game folder.

The packages carry Azahar **2127.1** unmodified from its official GitHub release:

| File | SHA-256 |
| --- | --- |
| `azahar-windows-msvc-2127.1.zip` | `9f66b733526d965a2a7fbc66b399075ab26d1f74d4bdc0c0d5fe08557769bcf2` |
| `azahar.AppImage` (Linux x86_64) | `da8c528b4af8a992a32e9dc1f388ba9a796b2d7fc481c53bd39533e049e099d1` |
| `azahar-unified-source-2127.1.tar.xz` | `09e50e7a9e4ed843cb3425cc484b65209d61e5ffd22d68577ce07707580adca5` |

To build packages with 3DS, download those three files from https://github.com/azahar-emu/azahar/releases/tag/2127.1 into `build/azahar/` (not committed). Without them the scripts still build and print a warning, and 3DS games show a message instead of opening.

- **Windows:** the zip is unpacked to `azahar\`. An empty `azahar\user\` folder puts Azahar in portable mode, so its settings and 3DS saves stay with the app folder. Keep that folder when updating. Azahar's Windows build needs the Microsoft Visual C++ 2015-2022 runtime, which most Windows PCs already have.
- **Linux:** the AppImage's file system is unpacked to `azahar/` at build time (`unsquashfs`), so FUSE is not needed. Azahar keeps its settings in `~/.local/share/azahar-emu`.

GPL-3.0 needs the corresponding source to be offered with the binaries: each release that includes Azahar attaches `azahar-unified-source-2127.1.tar.xz`, and `licenses/Azahar-SOURCE.txt` in the package says where it is.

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
- Controllers, longer play and other PCs have not been checked.
