// SPDX-License-Identifier: MIT - AI1 Emu contributors, 2026.
package io.github.bigbubbalewis.ai1emu;

import android.content.ClipData;
import android.content.ComponentName;
import android.content.Intent;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;

import org.libsdl.app.SDLActivity;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;

/**
 * The library: the SDL2 frontend (libmain.so, source/windows_preview.cpp). Games open in
 * GameActivity, in a separate process, and the library waits for them as it waits for the
 * runner programs on PC. The static methods are called from native code.
 */
public class MainActivity extends SDLActivity {
    private static final int PLAY = 77;
    private static volatile boolean gameRunning;
    private static volatile int gameExit;
    private static MainActivity self;

    @Override
    protected String[] getLibraries() { return new String[]{"SDL2", "main"}; }

    /** A game shortcut (LauncherActivity.PLAY) starts AI1 Emu with --play <game>. */
    @Override
    protected String[] getArguments() {
        String play = getIntent() != null ? getIntent().getStringExtra(LauncherActivity.PLAY) : null;
        return play != null ? new String[]{"--play", play} : new String[0];
    }

    private static volatile String pendingPlay = "";

    /** A shortcut tapped while the library is open: the library starts it (takePendingPlay). */
    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        String play = intent != null ? intent.getStringExtra(LauncherActivity.PLAY) : null;
        if (play != null && !gameRunning) pendingPlay = play;
    }

    public static String takePendingPlay() { String p = pendingPlay; pendingPlay = ""; return p; }

    @Override
    protected void onCreate(Bundle state) {
        self = this;
        super.onCreate(state);
    }

    @Override
    public void onWindowFocusChanged(boolean focus) {
        super.onWindowFocusChanged(focus);
        if (focus) fullScreen(this);
    }

    /** Hides the status and navigation bars; a swipe from the edge shows them for a moment. */
    @SuppressWarnings("deprecation")
    static void fullScreen(android.app.Activity a) {
        a.getWindow().getDecorView().setSystemUiVisibility(android.view.View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                | android.view.View.SYSTEM_UI_FLAG_FULLSCREEN | android.view.View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                | android.view.View.SYSTEM_UI_FLAG_LAYOUT_STABLE | android.view.View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                | android.view.View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION);
    }

    /** Where games, saves and settings live: AI1Emu/ on the phone, or the app's own folder. */
    public static String dataRoot() {
        File root;
        boolean shared = Build.VERSION.SDK_INT >= 30 ? Environment.isExternalStorageManager()
                : self != null && LauncherActivity.hasStorage(self);
        if (shared) root = new File(Environment.getExternalStorageDirectory(), "AI1Emu");
        else root = self.getExternalFilesDir(null);
        if (root == null) root = self.getFilesDir();
        root.mkdirs();
        return root.getAbsolutePath();
    }

    /** Folder that holds romfs/ (fonts and game databases unpacked by LauncherActivity). */
    public static String assetRoot() { return self.getFilesDir().getAbsolutePath(); }

    /** Whether a game's runner library (lib<name>.so) is in this APK. */
    public static boolean hasRunner(String name) {
        return new File(self.getApplicationInfo().nativeLibraryDir, "lib" + name + ".so").exists();
    }

    /** Opens a game: runner library name and its arguments (as on PC). */
    public static void startGame(String runner, String[] args) {
        gameRunning = true;
        gameExit = 0;
        final Intent i = new Intent(self, GameActivity.class);
        i.putExtra("runner", runner);
        i.putExtra("args", args);
        self.runOnUiThread(() -> self.startActivityForResult(i, PLAY));
    }

    /**
     * Opens a 3DS (kind 0) or GameCube / Wii (kind 1) game in the installed Azahar or Dolphin app,
     * as listed in ES-DE's Android launch rules. Returns "" when it opened, else the reason.
     */
    public static String openInApp(int kind, String path) {
        File game = new File(path);
        if (!game.isFile()) return "The game file is missing";
        String[][] apps = kind == 0
                ? new String[][]{{"org.azahar_emu.azahar", "org.citra.citra_emu.activities.EmulationActivity"},
                                 {"io.github.lime3ds.android", "org.citra.citra_emu.activities.EmulationActivity"}}
                : new String[][]{{"org.dolphinemu.dolphinemu", "org.dolphinemu.dolphinemu.ui.main.TvMainActivity"}};
        Uri uri = GameFiles.uriFor(game);
        for (String[] app : apps) {
            Intent i = new Intent();
            i.setComponent(new ComponentName(app[0], app[1]));
            if (kind == 0) {
                i.setAction(Intent.ACTION_VIEW);
                i.setDataAndType(uri, "application/octet-stream");
                i.addFlags(Intent.FLAG_ACTIVITY_CLEAR_TASK | Intent.FLAG_ACTIVITY_CLEAR_TOP);
            } else {
                i.setAction(Intent.ACTION_MAIN);
                i.putExtra("AutoStartFile", uri.toString());
                i.setClipData(ClipData.newRawUri("game", uri)); // carries the read grant with the extra
            }
            i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_GRANT_READ_URI_PERMISSION);
            if (i.resolveActivity(self.getPackageManager()) == null) continue;
            self.grantUriPermission(app[0], uri, Intent.FLAG_GRANT_READ_URI_PERMISSION);
            try { self.startActivity(i); return ""; } catch (Exception e) { return "Could not open " + (kind == 0 ? "Azahar" : "Dolphin"); }
        }
        return kind == 0 ? "Install the Azahar app to play 3DS games" : "Install the Dolphin app to play GameCube and Wii games";
    }

    public static boolean isGameRunning() { return gameRunning; }
    public static int gameExitCode() { return gameExit; }

    private static final int FOLDER = 79;
    private static volatile String pickedFolder = "";

    /** Settings > Library > Add a game folder: the system folder picker. */
    public static void pickFolder() {
        pickedFolder = "";
        self.runOnUiThread(() -> {
            try { self.startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), FOLDER); }
            catch (Exception e) { pickedFolder = "!"; }
        });
    }

    /** The chosen folder as a file path; "" while waiting, "-" if cancelled, "!" if it can't be read. Returned once. */
    public static String takePickedFolder() {
        String p = pickedFolder;
        if (!p.isEmpty()) pickedFolder = "";
        return p;
    }

    /**
     * A folder from the system picker as a path the native library can scan, e.g.
     * "primary:Games" becomes /storage/emulated/0/Games and "1234-ABCD:Roms" (an SD card)
     * /storage/1234-ABCD/Roms. Reading it needs "All files access"; null when that is missing.
     */
    private static String folderPath(android.net.Uri tree) {
        String id;
        try { id = android.provider.DocumentsContract.getTreeDocumentId(tree); } catch (Exception e) { return null; }
        if (!"com.android.externalstorage.documents".equals(tree.getAuthority()) || id == null) return null;
        int colon = id.indexOf(':');
        if (colon < 0) return null;
        String volume = id.substring(0, colon), rest = id.substring(colon + 1);
        File base = "primary".equalsIgnoreCase(volume) ? Environment.getExternalStorageDirectory() : new File("/storage/" + volume);
        File folder = rest.isEmpty() ? base : new File(base, rest);
        return folder.isDirectory() && folder.canRead() && folder.list() != null ? folder.getAbsolutePath() : null;
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request == PLAY) {
            gameExit = data != null ? data.getIntExtra("exit", 0) : 0;
            gameRunning = false;
        } else if (request == FOLDER) {
            if (result != RESULT_OK || data == null || data.getData() == null) { pickedFolder = "-"; return; }
            String path = folderPath(data.getData());
            pickedFolder = path != null ? path : "!";
        }
    }

    /** Settings > Updates (AppUpdate.java): "<phase>\n<percent>\n<message>". */
    public static String updateState() { return AppUpdate.state(); }

    /** Settings > Updates: "check" when the page opens, "press" for the update button. */
    public static void updateAction(String what) { AppUpdate.action(self, what); }

    /** HTTPS GET for box art and online cheats: the body; an empty array for 404; null for any other failure. */
    public static byte[] httpsGet(String address, int limit) {
        HttpURLConnection c = null;
        try {
            URL url = new URL(address);
            if (!"https".equals(url.getProtocol())) return null;
            c = (HttpURLConnection) url.openConnection();
            c.setInstanceFollowRedirects(false);
            c.setConnectTimeout(8000);
            c.setReadTimeout(30000);
            c.setRequestProperty("User-Agent", "AI1Emu-Android");
            int code = c.getResponseCode();
            if (code == 404) return new byte[0]; // not found: the caller tries other names
            if (code != 200) return null;
            try (InputStream in = c.getInputStream()) {
                ByteArrayOutputStream out = new ByteArrayOutputStream();
                byte[] buf = new byte[32768];
                int n;
                while ((n = in.read(buf)) > 0) {
                    out.write(buf, 0, n);
                    if (out.size() > limit) return null;
                }
                return out.toByteArray();
            }
        } catch (Exception e) {
            return null;
        } finally {
            if (c != null) c.disconnect();
        }
    }
}
