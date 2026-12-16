// SPDX-License-Identifier: MIT - AI1 Emu contributors, 2026.
package io.github.bigbubbalewis.ai1emu;

import android.content.Intent;
import android.os.Bundle;

import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;

import org.libsdl.app.SDLActivity;

/**
 * One game, in its own process (":game"), running a runner library such as librunner_mgba.so
 * (source/core_runner.cpp linked with one emulator core). When the game ends the process
 * ends too, so the next game starts clean, exactly like a runner program on PC.
 */
public class GameActivity extends SDLActivity {
    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        setResult(RESULT_OK);
    }

    @Override
    protected String[] getLibraries() {
        String runner = getIntent().getStringExtra("runner");
        return new String[]{"SDL2", runner != null ? runner : "runner_mgba"};
    }

    @Override
    protected String[] getArguments() {
        String[] args = getIntent().getStringArrayExtra("args");
        return args != null ? args : new String[0];
    }

    @Override
    public void onWindowFocusChanged(boolean focus) {
        super.onWindowFocusChanged(focus);
        if (focus) MainActivity.fullScreen(this);
    }

    /** Online cheat downloads from the in-game menu (native code calls it on this class). */
    public static byte[] httpsGet(String address, int limit) { return MainActivity.httpsGet(address, limit); }

    /** Game shortcut (source/game_shortcut.h): asks the home screen to pin one. "" when asked, else why not. */
    public static String pinShortcut(String name, String game, String iconPng) {
        android.app.Activity a = mSingleton;
        if (a == null) return "Shortcuts are not available right now";
        if (android.os.Build.VERSION.SDK_INT < 26) return "Home-screen shortcuts need Android 8 or newer";
        android.content.pm.ShortcutManager sm = a.getSystemService(android.content.pm.ShortcutManager.class);
        if (sm == null || !sm.isRequestPinShortcutSupported()) return "Your home screen app does not support shortcuts";
        Intent open = new Intent(a, LauncherActivity.class).setAction(Intent.ACTION_VIEW)
                .putExtra(LauncherActivity.PLAY, game).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        android.graphics.drawable.Icon icon = null;
        if (iconPng != null && !iconPng.isEmpty()) {
            android.graphics.Bitmap b = android.graphics.BitmapFactory.decodeFile(iconPng);
            if (b != null) icon = android.graphics.drawable.Icon.createWithBitmap(b);
        }
        if (icon == null) icon = android.graphics.drawable.Icon.createWithResource(a, a.getApplicationInfo().icon);
        String label = name.length() > 24 ? name.substring(0, 24) : name;
        android.content.pm.ShortcutInfo info = new android.content.pm.ShortcutInfo.Builder(a, "game-" + Integer.toHexString(game.hashCode()))
                .setShortLabel(label).setLongLabel(name).setIcon(icon).setIntent(open).build();
        try {
            if (!sm.requestPinShortcut(info, null)) return "Your home screen app did not add it";
        } catch (Exception e) {
            return "Could not add the shortcut";
        }
        return "";
    }

    private static final int PICK = 78;
    private static volatile String picked = "";

    /** Import save file: lets the player choose a file with the system picker. */
    public static void pickFile() {
        picked = "";
        final GameActivity a = (GameActivity) mSingleton;
        a.runOnUiThread(() -> {
            Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT);
            i.addCategory(Intent.CATEGORY_OPENABLE);
            i.setType("*/*");
            try { a.startActivityForResult(i, PICK); } catch (Exception e) { picked = "-"; }
        });
    }

    /** The picked file, copied into the app's cache; "" while waiting, "-" if cancelled. Returned once. */
    public static String takePickedFile() {
        String p = picked;
        if (!p.isEmpty()) picked = "";
        return p;
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request != PICK) return;
        if (result != RESULT_OK || data == null || data.getData() == null) { picked = "-"; return; }
        // Saves are small: refuse anything over 64 MB, like the PC drop does.
        File out = new File(getCacheDir(), "import-save.bin");
        try (InputStream in = getContentResolver().openInputStream(data.getData());
             FileOutputStream o = new FileOutputStream(out)) {
            byte[] buf = new byte[65536];
            long total = 0;
            int n;
            while ((n = in.read(buf)) > 0) {
                total += n;
                if (total > (64L << 20)) throw new java.io.IOException("too big");
                o.write(buf, 0, n);
            }
            picked = out.getAbsolutePath();
        } catch (Exception e) {
            picked = "-";
        }
    }

    /** Folder that holds romfs/ (fonts), for the runner's in-game menu. */
    public static String assetRoot() { return mSingleton.getFilesDir().getAbsolutePath(); }

    @Override
    protected void onDestroy() {
        super.onDestroy();
        // The emulator cores keep global state: never reuse this process for another game.
        android.os.Process.killProcess(android.os.Process.myPid());
    }
}
