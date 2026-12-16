// SPDX-License-Identifier: MIT - AI1 Emu contributors, 2026.
package io.github.bigbubbalewis.ai1emu;

import android.app.Activity;
import android.content.Intent;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.Build;
import android.provider.Settings;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.security.MessageDigest;
import java.util.Locale;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * Settings > Updates on Android: finds a newer AI1 Emu, downloads it and opens Android's
 * installer, which replaces the app and keeps its games, saves and settings.
 *
 * Where a newer version comes from, checked in this order:
 *  1. An APK the player copied into AI1Emu/updates/ (for example from a PC): used when it is
 *     AI1 Emu with a higher version code than the installed one.
 *  2. The newest GitHub release of BigBubbaLewis/AI1-Emu with an "...Android....apk" file and a
 *     SHA256SUMS.txt that lists it: used when its version is higher than the installed one.
 *     The download is checked against that SHA-256, its package name and version code before
 *     the installer opens; Android itself refuses an APK signed with a different key.
 *
 * Nothing is installed without the player: Android's installer always asks.
 * The native library polls state() each frame and calls action() for button presses.
 */
final class AppUpdate {
    static final String RELEASES = "https://api.github.com/repos/BigBubbaLewis/AI1-Emu/releases?per_page=20";
    static final int IDLE = 0, CHECKING = 1, LATEST = 2, AVAILABLE = 3, DOWNLOADING = 4, READY = 5, FAILED = 6;
    private static final long MAX_APK = 256L * 1024 * 1024;

    private static volatile int phase = IDLE, percent = 0;
    private static volatile String message = "";
    private static String apkUrl, apkSha, apkVersion;
    private static long apkSize;
    private static File staged;

    /** "<phase>\n<percent>\n<message>" for the native side. */
    static String state() { return phase + "\n" + percent + "\n" + message; }

    /** "check": opening Settings > Updates (checks once); "press": the update button. */
    static synchronized void action(Activity a, String what) {
        if (a == null) return;
        int p = phase;
        if (p == CHECKING || p == DOWNLOADING) return;
        if ("check".equals(what)) { if (p == IDLE) check(a); return; }
        if (p == AVAILABLE) download(a);
        else if (p == READY) install(a);
        else check(a);
    }

    private static void set(int p, String m) { message = m; phase = p; }

    private static PackageInfo installed(Activity a) throws Exception {
        return a.getPackageManager().getPackageInfo(a.getPackageName(), 0);
    }

    @SuppressWarnings("deprecation")
    static long code(PackageInfo info) { return Build.VERSION.SDK_INT >= 28 ? info.getLongVersionCode() : info.versionCode; }

    /** The x.y.z at the start of a version name or tag ("v0.5.30-preview" -> {0,5,30}), or null. */
    static int[] version(String s) {
        if (s == null) return null;
        Matcher m = Pattern.compile("^v?(\\d{1,4})\\.(\\d{1,4})\\.(\\d{1,4})").matcher(s.trim());
        if (!m.find()) return null;
        return new int[]{Integer.parseInt(m.group(1)), Integer.parseInt(m.group(2)), Integer.parseInt(m.group(3))};
    }

    static boolean newer(int[] a, int[] b) {
        for (int i = 0; i < 3; ++i) if (a[i] != b[i]) return a[i] > b[i];
        return false;
    }

    private static String text(int[] v) { return v[0] + "." + v[1] + "." + v[2]; }

    private static void check(final Activity a) {
        percent = 0;
        set(CHECKING, "Looking for a newer version...");
        new Thread(() -> {
            try {
                PackageInfo self = installed(a);
                int[] current = version(self.versionName);
                if (current == null) { set(FAILED, "Could not read this app's version."); return; }
                // 1. AI1Emu/updates/ on this device.
                File local = localUpdate(a, self);
                if (local != null) {
                    staged = local;
                    PackageInfo info = a.getPackageManager().getPackageArchiveInfo(local.getAbsolutePath(), 0);
                    set(READY, "Found AI1 Emu " + info.versionName.replace("-android-preview", "") + " in AI1Emu/updates. Press A or tap to install it: your games, saves and settings stay.");
                    return;
                }
                // 2. GitHub releases.
                String json = new String(get(RELEASES, 4 * 1024 * 1024), "UTF-8");
                JSONArray releases = new JSONArray(json);
                for (int i = 0; i < releases.length(); ++i) {
                    JSONObject r = releases.getJSONObject(i);
                    if (r.optBoolean("draft")) continue;
                    JSONArray assets = r.optJSONArray("assets");
                    if (assets == null) continue;
                    JSONObject apk = null, sums = null;
                    for (int j = 0; j < assets.length(); ++j) {
                        JSONObject f = assets.getJSONObject(j);
                        String name = f.optString("name");
                        String lower = name.toLowerCase(Locale.ROOT);
                        if (lower.endsWith(".apk") && lower.contains("android") && apk == null) apk = f;
                        if (name.equals("SHA256SUMS.txt")) sums = f;
                    }
                    if (apk == null) continue; // a Switch or PC release: look further back
                    int[] v = version(r.optString("tag_name"));
                    if (v == null || !newer(v, current)) {
                        set(LATEST, "You have the newest version (" + text(current) + ").");
                        return;
                    }
                    if (sums == null) { set(FAILED, "Version " + text(v) + " has no checksum file, so it can't be checked. Nothing was downloaded."); return; }
                    String list = new String(get(sums.getString("browser_download_url"), 256 * 1024), "UTF-8");
                    String sha = null;
                    for (String line : list.split("\n")) {
                        String[] parts = line.trim().split("\\s+\\*?");
                        if (parts.length == 2 && parts[1].equals(apk.getString("name")) && parts[0].matches("[0-9a-fA-F]{64}")) sha = parts[0].toLowerCase(Locale.ROOT);
                    }
                    if (sha == null) { set(FAILED, "Version " + text(v) + " is not in its checksum file, so it can't be checked. Nothing was downloaded."); return; }
                    long size = apk.optLong("size");
                    if (size <= 0 || size > MAX_APK) { set(FAILED, "Version " + text(v) + " has an unexpected size. Nothing was downloaded."); return; }
                    apkUrl = apk.getString("browser_download_url");
                    apkSha = sha;
                    apkSize = size;
                    apkVersion = text(v);
                    set(AVAILABLE, "Version " + apkVersion + " is available (" + (size + 524288) / 1048576 + " MB). Press A or tap to download it.");
                    return;
                }
                set(LATEST, "You have the newest version (" + text(current) + "). No newer Android version has been published.");
            } catch (Exception e) {
                set(FAILED, "Could not check for updates. Check the internet connection and try again.");
            }
        }, "AI1 update check").start();
    }

    /** The newest AI1 Emu APK in AI1Emu/updates/ that is newer than the installed app, or null. */
    private static File localUpdate(Activity a, PackageInfo self) {
        File[] files = new File(MainActivity.dataRoot(), "updates").listFiles();
        if (files == null) return null;
        File best = null;
        long bestCode = code(self);
        PackageManager pm = a.getPackageManager();
        for (File f : files) {
            if (!f.isFile() || !f.getName().toLowerCase(Locale.ROOT).endsWith(".apk")) continue;
            PackageInfo info = pm.getPackageArchiveInfo(f.getAbsolutePath(), 0);
            if (info == null || !a.getPackageName().equals(info.packageName)) continue;
            if (code(info) > bestCode) { bestCode = code(info); best = f; }
        }
        return best;
    }

    private static void download(final Activity a) {
        percent = 0;
        set(DOWNLOADING, "Downloading version " + apkVersion + "...");
        new Thread(() -> {
            File out = new File(a.getCacheDir(), "ai1emu-update.apk");
            out.delete();
            HttpURLConnection c = null;
            try {
                c = open(apkUrl);
                if (c.getResponseCode() != 200) throw new Exception("HTTP " + c.getResponseCode());
                MessageDigest sha = MessageDigest.getInstance("SHA-256");
                long got = 0;
                try (InputStream in = c.getInputStream(); OutputStream o = new FileOutputStream(out)) {
                    byte[] buf = new byte[65536];
                    int n;
                    while ((n = in.read(buf)) > 0) {
                        got += n;
                        if (got > apkSize) throw new Exception("too big");
                        sha.update(buf, 0, n);
                        o.write(buf, 0, n);
                        percent = (int) (got * 100 / apkSize);
                    }
                }
                if (got != apkSize || !hex(sha.digest()).equals(apkSha)) { out.delete(); set(FAILED, "The download did not match its checksum and was deleted. Try again."); return; }
                PackageInfo info = a.getPackageManager().getPackageArchiveInfo(out.getAbsolutePath(), 0);
                if (info == null || !a.getPackageName().equals(info.packageName) || code(info) <= code(installed(a))) {
                    out.delete();
                    set(FAILED, "The download is not a newer AI1 Emu, so it was deleted.");
                    return;
                }
                staged = out;
                set(READY, "Version " + apkVersion + " is ready. Press A or tap to install it: your games, saves and settings stay.");
            } catch (Exception e) {
                out.delete();
                set(FAILED, "The download stopped. Check the internet connection and try again.");
            } finally {
                if (c != null) c.disconnect();
            }
        }, "AI1 update download").start();
    }

    private static void install(Activity a) {
        File f = staged;
        if (f == null || !f.isFile()) { set(IDLE, ""); check(a); return; }
        try {
            if (Build.VERSION.SDK_INT >= 26 && !a.getPackageManager().canRequestPackageInstalls()) {
                a.startActivity(new Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES, Uri.parse("package:" + a.getPackageName())));
                message = "Turn on \"Allow from this source\" for AI1 Emu, come back, then press A or tap again to install.";
                return;
            }
            Intent i = new Intent(Intent.ACTION_VIEW);
            i.setDataAndType(GameFiles.uriFor(f), "application/vnd.android.package-archive");
            i.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_ACTIVITY_NEW_TASK);
            a.startActivity(i);
            message = "Android's installer is open. Choose Update (or Install) there. If you cancelled it, press A or tap to open it again.";
        } catch (Exception e) {
            set(FAILED, "Android's installer could not be opened.");
        }
    }

    private static HttpURLConnection open(String address) throws Exception {
        URL url = new URL(address);
        if (!"https".equals(url.getProtocol())) throw new Exception("not https");
        HttpURLConnection c = (HttpURLConnection) url.openConnection();
        c.setInstanceFollowRedirects(true); // GitHub downloads redirect to its file host (https only)
        c.setConnectTimeout(10000);
        c.setReadTimeout(30000);
        c.setRequestProperty("User-Agent", "AI1Emu-Android");
        c.setRequestProperty("Accept", address.startsWith("https://api.github.com/") ? "application/vnd.github+json" : "*/*");
        return c;
    }

    private static byte[] get(String address, int limit) throws Exception {
        HttpURLConnection c = open(address);
        try {
            if (c.getResponseCode() != 200) throw new Exception("HTTP " + c.getResponseCode());
            try (InputStream in = c.getInputStream()) {
                ByteArrayOutputStream out = new ByteArrayOutputStream();
                byte[] buf = new byte[32768];
                int n;
                while ((n = in.read(buf)) > 0) {
                    out.write(buf, 0, n);
                    if (out.size() > limit) throw new Exception("too big");
                }
                return out.toByteArray();
            }
        } finally {
            c.disconnect();
        }
    }

    private static String hex(byte[] b) {
        StringBuilder s = new StringBuilder();
        for (byte x : b) s.append(String.format(Locale.ROOT, "%02x", x & 0xff));
        return s.toString();
    }
}
