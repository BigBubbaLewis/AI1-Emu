# AI1 AutoTune (in development, 0.5.29)

AutoTune picks emulator settings for one game on one device from real measurements. It is in the
source for Switch, Windows, Linux and Android, but **it has not been run on any real device or
with any real game yet**. See [Verification status](#verification-status) before relying on it.

## What it does

Open a game, open the in-game menu and choose **AutoTune**. The page shows:

- the device's hardware, as read from the system (anything the system doesn't report is shown as
  "unknown", never guessed),
- the settings AutoTune can try for this game, greyed out when the running emulator doesn't
  offer them,
- the mode (see below), the in-game monitor setting, and the last results.

**Run AutoTune** keeps the game's current place as a starting point, closes the game normally
(its own save is written as usual) and then starts the emulator once for each configuration.
Every test:

1. loads the starting point, with no buttons pressed,
2. plays a warm-up that is **not measured** (3 seconds; 6 seconds for N64 and PSP, whose OpenGL
   shaders compile the first time they are needed), counting long first-time frames separately,
3. measures 10 seconds: frames shown per second (average, 1% low, slowest), game speed in % of
   the game's own rate, time spent inside the emulator per frame (mean and 99th percentile),
   one-off hitches, and the app's memory use at the end.

A configuration that can't keep up is never followed by a heavier one of the same kind (for
example, if 640×480 ran under 90% speed, 960×720 is skipped). A test that crashes, closes or
can't load is recorded as failed and the next one starts. B, + / − or the top-right corner
cancels at any moment; the game then returns to the starting point and nothing changes.

At the end the game is back where it was, with a before/after table. **Nothing changes until you
choose "Use recommended settings"**. Rewind changes at once; emulator settings start with the
game, so AutoTune offers to restart it right away (it saves and comes back to the same moment).

### Modes

| Mode | Picks |
| --- | --- |
| Max performance | The configuration with the most time to spare per frame |
| Balanced (default) | The sharpest picture that keeps full speed while using at most 75% of each frame's time |
| Max quality | The sharpest picture that keeps full speed |
| Battery saver | The least work per frame that keeps full speed |
| Custom | Your rules: the lowest picture level allowed, whether rewind may be turned off, and 100% or 95% speed |

"Keeps full speed" means: at least 98.5% game speed (95% for Custom 95%), a 1% low of at least 90%
of the game's frame rate, and no more than 6 one-off hitches a minute. When nothing qualifies,
AutoTune offers the fastest configuration it measured and says that none kept up.

### What it can change

Only these settings, only to these values, and only when the running emulator itself declares
the setting and value:

| Console | Setting | Values |
| --- | --- | --- |
| N64 (GLideN64) | Internal resolution | 320×240, 640×480, 960×720, 1280×960 (the runner's frame buffer holds up to 1280×960) |
| PSP (PPSSPP, PC and Android) | Internal resolution | 480×272, 960×544 |
| 3DS (Azahar core, Android and Windows) | Internal resolution | 1× (400×240), 2×, 3× (the large-screen layout stays 1920×960 up to 3×, which the runner's frame buffer holds) |
| PS1 (PCSX ReARMed) | Enhanced resolution | Off / 2× — only in builds with the NEON GPU (Switch, Android); the PC builds don't offer it |
| DS (melonDS) | 3D rendering | Two cores (threaded) / one core |
| GBA, GB, GBC, NES, SNES, Genesis, Master System, Game Gear | AI1 Emu's rewind snapshots | On / off — only tested when you have rewind switched on |

AutoTune **never changes CPU or GPU clocks** (no overclocking on any device) and never changes
any other emulator option. Settings read back from a profile file are checked against the same
list before they are used.

### The in-game monitor

AutoTune → Monitor while playing:

- **Off**
- **Suggest** (default): if the game runs under 95% speed for 10 of 12 seconds of normal play
  (pauses, menus, fast forward and rewind don't count), a short message suggests AutoTune. It
  speaks once per session and only re-arms after 30 good seconds in a row.
- **Adjust**: as Suggest, but where a change is safe to make while playing it is made — today
  that is only turning rewind snapshots off. Resolution and renderer changes always need a
  restart, so they are only suggested.

## Profiles

One profile per game per device: `autotune/profiles/<device id>/<console>/<game file>.profile`
in the data folder. It records the device id and name, a hardware fingerprint (device class, CPU,
threads, RAM to the nearest 0.5 GB, GPU), AI1 Emu's version, the emulator core's name and
version, the mode, the chosen settings, and every measured result. It is applied automatically
when the game starts. **Reset** removes it (a `.bak` copy is kept); **Run AutoTune** again
replaces it.

A profile is marked **Stale** (and the page says why) when the core version, AI1 Emu's version
or the hardware fingerprint no longer match. Stale profiles still apply until you rerun or reset.

`autotune/device.txt` holds a random id for this device. It is not the Wi-Fi pairing secret.

### Safety

- ROMs are only read, never written.
- During tests nothing is saved: battery saves, save slots, play time, "last played" and
  automatic save backups are left alone; the emulator's save folder points at an empty scratch
  folder (DS saves are copied there first so the game sees them, and the copy is thrown away).
- Before a profile is replaced its old copy goes to `.bak` and `autotune/journal.txt` notes the
  change; if the app stops half way, the next launch puts the old profile back.
- If the app or console stops during a run, the next normal launch clears the run, says
  "AutoTune was interrupted, so this game's settings were not changed" and plays as before.

## Wi-Fi sync

Profiles travel with home Wi-Fi sync (`@autotune` in `source/lan_share.cpp`), one way per device:
each device uploads its own profiles to the PC (a backup) and downloads other devices' profiles
as copies. A device never replaces its own profiles with anything from the PC, and the PC refuses
an upload into its own device folder. Profiles from other devices are counted on the AutoTune
page but never applied: each device always uses only the profile measured on itself. A profile
reset on a device is not brought back by sync (the PC keeps its backup copy). `.bak` files and the
journal are not synced.

## Where it works

| | Switch | Windows / Linux | Android |
| --- | --- | --- | --- |
| NES, SNES, Genesis, MS, GG, PS1 | Yes | Yes | Yes |
| DS | Yes | Yes | Yes |
| N64 | Yes | Yes | Yes |
| PSP | — (no PSP on Switch) | Yes | Yes |
| GBA, GB, GBC | No: these run inside the library, which can't restart itself for each test (page greyed out with that reason) | Yes | Yes |
| 3DS | No (Dekopon is a separate app) | Windows: yes (in development), same as Android; Linux: no, Azahar is a separate app | Yes (in development): tests run on a scratch copy of Azahar's own folder (game saves, system memory, shader cache); the real folder is only read. Warm-up is 10 seconds for shader compiles |
| GameCube, Wii, PS2, Wii U | — | No: Dolphin, PCSX2 and Cemu run as separate apps; AutoTune can't measure or change them | No |

On PC and Android the library starts the emulator again for each test (`autotune/relaunch.txt`,
at most 24 restarts per run). On Switch each emulator chainloads itself between tests.

## Limits of the numbers

- "ms per frame" is the time spent inside the emulator's `retro_run`. On N64 and PSP the GPU may
  still be drawing after that returns, so GPU-bound slowdowns show up in the speed and 1% low but
  not fully in ms per frame.
- Memory is the whole app's (on Switch: memory used from the pool given to AI1 Emu, not the whole
  console).
- One 10-second scene from one starting point: a different scene of the same game can behave
  differently. Run AutoTune again from a busy scene if the game slows down elsewhere.
- Hardware fields depend on what each system reports: Switch shows the model (Erista / Mariko),
  firmware, memory pool, handheld/docked screen and battery; Windows the CPU name, threads, RAM,
  Windows version and GPU (from OpenGL, when it can be read); Linux and Android read `/proc` and
  system properties.

These numbers are AutoTune's own measurements for choosing settings. They are not benchmark
reports; for those follow [BENCHMARKING.md](BENCHMARKING.md).

## Verification status

Checked on 2026-12-15 against the uncommitted 0.5.29 source (branch
`feature/v0.5-redesign-ingame-menu`), on one Windows 11 PC:

| Check | Result |
| --- | --- |
| Switch build (devkitPro devkitA64, libnx) | Compiles and links: the library and the melonDS, FCEUmm, Snes9x, Genesis Plus GX, PCSX ReARMed and Mupen64Plus-Next runners, no warnings in the AutoTune code. NROs not packed or installed |
| Windows build (MinGW-w64 GCC 13, cross-compiled in WSL) | Compiles and links: the library and all 8 runners (including PPSSPP). Not packaged or started |
| Linux build (GCC, WSL Ubuntu 24.04) | Compiles and links: the library and all 8 runners. Not packaged or started |
| Android (`ndk-build`) | Not built |
| Host tests (`scripts/run-host-tests.sh`, MinGW build run on Windows) | `autotune_test` (knob whitelist, test plans, mode choices, frame-timing maths on synthetic timings, monitor hysteresis, profiles with journal recovery and staleness, other-device profiles, runs, launches, relaunch requests, scratch saves, hardware text parsing); `game_session_test` (starts a run from the menu, one real 10-second test through the in-game menu code with a fake emulator, checks that no save, slot, play time or setting file changed, stops the next test, shows the results back at the starting point, uses and resets the profile); `lan_share_test` (profile sync one way per device over loopback) |
| Real emulator cores, real games | Not run |
| Switch, Windows, Linux or Android device | Not run. The restart between tests (Switch chainload, PC/Android `relaunch.txt`) is compile-checked only |
| Look of the AutoTune page and test card | Drawn in the tests, never looked at |

**No measured result exists yet.** Any FPS, speed or ms figure the app shows comes from your own
device at the time it runs.
