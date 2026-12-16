// SPDX-License-Identifier: MIT - AI1 Emu contributors, 2026.
package io.github.bigbubbalewis.ai1emu;

import android.app.Activity;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.provider.Settings;
import android.util.TypedValue;
import android.view.Gravity;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;

import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;

/**
 * First screen. Unpacks the fonts and databases the native code reads from romfs/, asks once
 * for access to the phone's storage (so games can be copied into the AI1Emu folder), then
 * opens the library. Without access, AI1 Emu uses its own app folder instead.
 */
public class LauncherActivity extends Activity {
    private static final int ASK_LEGACY = 1;
    private boolean asked;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        unpackAssets();
        asked = prefs().getBoolean("askedStorage", false);
        if (hasStorage() || asked) openLibrary();
        else showStorageQuestion();
    }

    @Override
    protected void onResume() {
        super.onResume();
        // Back from Android's "All files access" page.
        if (asked && !isFinishing()) openLibrary();
    }

    private SharedPreferences prefs() { return getSharedPreferences("ai1emu", MODE_PRIVATE); }

    static boolean hasStorage(Activity a) {
        if (Build.VERSION.SDK_INT >= 30) return Environment.isExternalStorageManager();
        return a.checkSelfPermission(android.Manifest.permission.WRITE_EXTERNAL_STORAGE) == PackageManager.PERMISSION_GRANTED;
    }
    private boolean hasStorage() { return hasStorage(this); }

    /** Extra of a game shortcut's intent: the game file to start (GameActivity.pinShortcut). */
    static final String PLAY = "io.github.bigbubbalewis.ai1emu.PLAY";

    private void openLibrary() {
        Intent library = new Intent(this, MainActivity.class);
        String play = getIntent() != null ? getIntent().getStringExtra(PLAY) : null;
        if (play != null) library.putExtra(PLAY, play);
        startActivity(library);
        finish();
        overridePendingTransition(0, 0);
    }

    private void markAsked() {
        asked = true;
        prefs().edit().putBoolean("askedStorage", true).apply();
    }

    private void askForStorage() {
        markAsked();
        if (Build.VERSION.SDK_INT >= 30) {
            try {
                startActivity(new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION, Uri.parse("package:" + getPackageName())));
            } catch (Exception e) {
                startActivity(new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION));
            }
        } else {
            requestPermissions(new String[]{android.Manifest.permission.WRITE_EXTERNAL_STORAGE}, ASK_LEGACY);
        }
    }

    @Override
    public void onRequestPermissionsResult(int code, String[] permissions, int[] results) {
        if (code == ASK_LEGACY) openLibrary();
    }

    private int dp(float v) { return (int) TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, v, getResources().getDisplayMetrics()); }

    private Button pill(String label, boolean primary) {
        Button b = new Button(this);
        b.setText(label);
        b.setAllCaps(false);
        b.setTextSize(17);
        b.setTypeface(Typeface.DEFAULT_BOLD);
        b.setTextColor(primary ? Color.WHITE : Color.parseColor("#E8E8EE"));
        GradientDrawable bg = new GradientDrawable();
        bg.setCornerRadius(dp(28));
        bg.setColor(primary ? Color.parseColor("#1E9BE6") : Color.parseColor("#2C2D33"));
        b.setBackground(bg);
        b.setPadding(dp(28), 0, dp(28), 0);
        return b;
    }

    private void showStorageQuestion() {
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setGravity(Gravity.CENTER);
        root.setBackgroundColor(Color.parseColor("#141417"));
        root.setPadding(dp(48), dp(24), dp(48), dp(24));

        TextView title = new TextView(this);
        title.setText("Where are your games?");
        title.setTextColor(Color.WHITE);
        title.setTextSize(28);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        title.setGravity(Gravity.CENTER);
        root.addView(title);

        TextView body = new TextView(this);
        body.setText("AI1 Emu reads your own game files from the AI1Emu folder on your phone, "
                + "for example AI1Emu/roms/gba/. To use that folder, allow \"All files access\" on the next screen.\n\n"
                + "Without it, AI1 Emu keeps everything in its own app folder (Android/data/…), which most file managers can't open.");
        body.setTextColor(Color.parseColor("#B4B4BE"));
        body.setTextSize(16);
        body.setGravity(Gravity.CENTER);
        body.setPadding(0, dp(14), 0, dp(26));
        body.setMaxWidth(dp(620));
        root.addView(body);

        LinearLayout row = new LinearLayout(this);
        row.setGravity(Gravity.CENTER);
        Button allow = pill("Allow access", true);
        allow.setOnClickListener(v -> askForStorage());
        Button skip = pill("Not now", false);
        skip.setOnClickListener(v -> { markAsked(); openLibrary(); });
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.WRAP_CONTENT, dp(56));
        lp.setMargins(dp(8), 0, dp(8), 0);
        row.addView(allow, lp);
        row.addView(skip, lp);
        root.addView(row);
        setContentView(root);
        allow.requestFocus(); // controller and TV remotes start on the main button
    }

    /**
     * Copies assets/romfs/ (fonts, game databases) to files/romfs/, and assets/ppsspp/ (the PSP
     * emulator's own fonts and compatibility list) to files/ppsspp/, when this version has not
     * unpacked them yet.
     */
    private void unpackAssets() {
        try {
            long version = Build.VERSION.SDK_INT >= 28 ? getPackageManager().getPackageInfo(getPackageName(), 0).getLongVersionCode()
                                                       : getPackageManager().getPackageInfo(getPackageName(), 0).versionCode;
            String stamp = version + "-" + getPackageManager().getPackageInfo(getPackageName(), 0).lastUpdateTime;
            if (stamp.equals(prefs().getString("assets", ""))) return;
            copyTree("romfs", new File(getFilesDir(), "romfs"));
            copyTree("ppsspp", new File(getFilesDir(), "ppsspp"));
            prefs().edit().putString("assets", stamp).apply();
        } catch (Exception e) {
            android.util.Log.e("AI1Emu", "Could not unpack assets", e);
        }
    }

    /** Copies an assets folder and its subfolders (a name with no entries is a file). */
    private void copyTree(String path, File out) throws java.io.IOException {
        String[] names = getAssets().list(path);
        if (names == null || names.length == 0) {
            try (InputStream in = getAssets().open(path); OutputStream o = new FileOutputStream(out)) {
                byte[] buf = new byte[65536];
                int n;
                while ((n = in.read(buf)) > 0) o.write(buf, 0, n);
            } catch (java.io.FileNotFoundException missing) {
                // an empty folder, or not in this APK
            }
            return;
        }
        out.mkdirs();
        for (String name : names) copyTree(path + "/" + name, new File(out, name));
    }
}
