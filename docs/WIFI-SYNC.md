# Home Wi-Fi sync

Moved from the README on 2026-12-16 so the README stays short; nothing here was removed.

Copy your games and keep your saves the same on every device, without accounts or a server. AI1 Emu on your PC is the hub; your Switch and Android devices sync with it over your home Wi-Fi.

**Set it up once**

1. On the PC, open AI1 Emu, go to **Settings → Library** and turn on **Share games on home Wi-Fi**. If Windows Firewall asks, allow AI1 Emu on **private** networks. Sharing is off until you turn it on; the first time the PC app opens with games in its library, a tip at the bottom of the screen points to this switch (shown once).
2. On your Switch or Android device, on the same Wi-Fi, open AI1 Emu and choose **Settings → Library → Sync with your PC → Sync now**. The device shows a 6-digit code.
3. The PC asks **"Sync with Android device?"** (or Nintendo Switch) and shows the same code. If the codes match, choose **Allow**. That's it: from then on the device syncs by itself a few seconds after its library opens.

**Pairing (in development, 0.5.29).** The PC only shares with devices you allowed, so other people on the same Wi-Fi can't copy your games or saves. Each device keeps a random secret in `wifi-device.txt` and the PC keeps a fingerprint (SHA-256) of each allowed one in `wifi-paired.txt`. An automatic sync from a device that isn't allowed yet gets nothing and doesn't make the PC ask; only **Sync now** asks. On the PC, highlight **Share games on home Wi-Fi** and press **X** to forget every paired device. Sync traffic is not encrypted, so use it on your own home network. Checked with the host test (an unpaired device gets nothing, a refused one gets nothing, an allowed one syncs, forgetting works); not yet tried on a real device. Devices that synced before pairing existed need to pair once.

**PC to PC** (in development, 0.5.29)

Two PCs sync the same way: one shares, the other syncs with it.

1. On the PC that has the games, turn on **Settings → Library → Share games on home Wi-Fi**.
2. On the other PC, choose **Settings → Library → Sync with another PC → Sync now**, and allow it on the first PC when the codes match.

The second PC then gets the games and saves it doesn't have, sends its own games and saves to the first PC, and syncs by itself a few seconds after AI1 Emu opens (and before and after each game) from then on. A PC never finds its own sharing. The first PC can sync with your Switch and phone at the same time. Checked with the host test only (one program acting as both PCs); not yet between two real PCs.

**What happens then**

- Games on the PC that the device doesn't have are copied into the device's `roms/<console>/` folders (a `.cue` brings its tracks). The device's library updates when they arrive.
- **Games go both ways** (in development, 0.5.29): the device also sends the PC the games it has that the PC doesn't (a disc's tracks first, the game file last), into the PC's `data/roms/<console>/`. If the Wi-Fi drops, the next try carries on from what the PC already got (kept in a `.part` file there). The PC lists them when they arrive. The PC needs room for the game plus 256 MB; otherwise the device says so and sends it next time. Checked with the host test only.
- If the Wi-Fi drops during a game download, the device reconnects and carries on from where it stopped (up to 6 tries). What it already got is kept in a `.part` file, so the next sync continues from there too. The Switch doesn't auto-sleep while a sync runs. (In development, 0.5.29; checked with the host test only.)
- Switch SD cards formatted as FAT32 can't hold files of 4 GB or more (some 3DS games). The Switch skips those games and says so; formatting the card as exFAT allows them.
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
