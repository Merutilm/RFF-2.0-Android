//
// Modified by Claude Opus 5.5 on 2026-12-15.
//   New file for the Android port: NativeActivity subclass for what native code can not do alone
//   (file picker, soft keyboard text, immersive full screen, log dump).
//
package com.merutilm.rff;

import android.app.NativeActivity;
import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;
import android.provider.OpenableColumns;
import android.view.KeyEvent;
import android.view.View;
import android.database.Cursor;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.ArrayList;
import java.util.Iterator;
import java.util.concurrent.ConcurrentLinkedQueue;

/**
 * The app runs as a NativeActivity: the whole renderer lives in librff.so (android_main in Main.cpp).
 * This class only adds the pieces that need the Java API:
 * <ul>
 *   <li>Storage Access Framework file picker for open/save (pickFile / onActivityResult / commitExports)</li>
 *   <li>text typed on the soft keyboard, polled by native code for ImGui text fields (pollUnicodeChar)</li>
 *   <li>immersive full screen (system bars hidden, swipe to show them temporarily)</li>
 *   <li>logcat dumps to files the user can send in bug reports (dumpLog)</li>
 * </ul>
 */
public class RffActivity extends NativeActivity {
    static {
        System.loadLibrary("rff");
    }

    private static final int REQ_OPEN = 7001;
    private static final int REQ_SAVE = 7002;

    private final ConcurrentLinkedQueue<Integer> unicodeQueue = new ConcurrentLinkedQueue<>();
    private String pendingExt = "";

    /** A finished-looking temp file waiting to be copied to its SAF destination. */
    private static final class PendingExport {
        final File tmp;
        final Uri dest;
        long lastSize = -1;
        long lastModified = -1;
        long stableSince = 0;
        final long created = System.currentTimeMillis();

        PendingExport(File tmp, Uri dest) {
            this.tmp = tmp;
            this.dest = dest;
        }
    }

    private final ArrayList<PendingExport> exports = new ArrayList<>();

    public native void nativeFilePicked(String path);

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        // The previous run's log is still in the logcat buffer at this point (a crash or a freeze ends that run), so
        // saving it now captures what happened. Readable without root under Android/data/com.merutilm.rff/files.
        dumpLog("prev_run_log.txt");
        super.onCreate(savedInstanceState);
        hideSystemBars();
        // second dump a few seconds later: captures the log of this run (e.g. a crash during startup is in the next start's dump)
        new Thread(new Runnable() {
            @Override
            public void run() {
                try {
                    Thread.sleep(6000);
                } catch (InterruptedException ignored) {
                }
                dumpLog("this_run_log.txt");
            }
        }).start();
    }

    /** Saves this app's own logcat lines to <externalFilesDir>/name (Android/data/com.merutilm.rff/files). */
    private void dumpLog(final String name) {
        try {
            final File dir = getExternalFilesDir(null);
            if (dir == null) return;
            final Process p = Runtime.getRuntime().exec(new String[]{"logcat", "-d", "-v", "time", "-t", "4000"});
            try (InputStream in = p.getInputStream(); OutputStream out = new FileOutputStream(new File(dir, name))) {
                final byte[] buf = new byte[1 << 14];
                int n;
                while ((n = in.read(buf)) > 0) out.write(buf, 0, n);
            }
        } catch (Throwable ignored) {
        }
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) hideSystemBars();
    }

    private void hideSystemBars() {
        getWindow().getDecorView().setSystemUiVisibility(
                View.SYSTEM_UI_FLAG_LAYOUT_STABLE | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                        | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                        | View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
    }

    // ---- soft keyboard text for ImGui ----

    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        if (event.getAction() == KeyEvent.ACTION_DOWN || event.getAction() == KeyEvent.ACTION_MULTIPLE) {
            final int c = event.getUnicodeChar(event.getMetaState());
            if (event.getAction() == KeyEvent.ACTION_MULTIPLE && event.getCharacters() != null) {
                final String s = event.getCharacters();
                for (int i = 0; i < s.length(); ) {
                    final int cp = s.codePointAt(i);
                    unicodeQueue.add(cp);
                    i += Character.charCount(cp);
                }
            } else if (c != 0 && (c & KeyCharacterMapCombiningMask) == 0) {
                unicodeQueue.add(c);
            }
        }
        return super.dispatchKeyEvent(event);
    }

    private static final int KeyCharacterMapCombiningMask = 0x80000000;

    /** Polled from native: returns 0 when empty. */
    public int pollUnicodeChar() {
        final Integer v = unicodeQueue.poll();
        return v == null ? 0 : v;
    }

    // ---- SAF ----

    /** mode: 0 = open, 1 = save. Called from the native thread. */
    // Opens the system picker on the UI thread. The answer always comes back through nativeFilePicked(): a temp
    // file path, or null when cancelled or failed (so the waiting native thread never waits forever).
    public void pickFile(final int mode, final String ext) {
        pendingExt = ext == null ? "" : ext;
        runOnUiThread(new Runnable() {
            @Override
            public void run() {
                try {
                    Intent intent;
                    if (mode == 0) {
                        intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
                        intent.addCategory(Intent.CATEGORY_OPENABLE);
                        intent.setType("*/*");
                        startActivityForResult(intent, REQ_OPEN);
                    } else {
                        intent = new Intent(Intent.ACTION_CREATE_DOCUMENT);
                        intent.addCategory(Intent.CATEGORY_OPENABLE);
                        intent.setType("application/octet-stream");
                        intent.putExtra(Intent.EXTRA_TITLE, "untitled" + (pendingExt.isEmpty() ? "" : "." + pendingExt));
                        startActivityForResult(intent, REQ_SAVE);
                    }
                } catch (Throwable t) {
                    nativeFilePicked(null);
                }
            }
        });
    }

    private String displayName(Uri uri) {
        try (Cursor c = getContentResolver().query(uri, null, null, null, null)) {
            if (c != null && c.moveToFirst()) {
                final int i = c.getColumnIndex(OpenableColumns.DISPLAY_NAME);
                if (i >= 0) return c.getString(i);
            }
        } catch (Throwable ignored) {
        }
        return null;
    }

    private static String sanitize(String n) {
        return n.replaceAll("[\\\\/:*?\"<>|]", "_");
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode != REQ_OPEN && requestCode != REQ_SAVE) return;
        if (resultCode != RESULT_OK || data == null || data.getData() == null) {
            nativeFilePicked(null);
            return;
        }
        // Native code works with plain paths, so a temp file in the cache stands in for the content:// document.
        // The nanoTime prefix keeps names unique; the original display name keeps the extension RFF checks.
        final Uri uri = data.getData();
        final File dir = new File(getCacheDir(), "io");
        //noinspection ResultOfMethodCallIgnored
        dir.mkdirs();
        String name = displayName(uri);
        if (name == null || name.isEmpty()) name = "file" + (pendingExt.isEmpty() ? "" : "." + pendingExt);
        name = sanitize(name);
        if (!pendingExt.isEmpty() && !name.contains(".")) name = name + "." + pendingExt;

        final File target = new File(dir, System.nanoTime() + "_" + name);
        if (requestCode == REQ_OPEN) {
            try (InputStream in = getContentResolver().openInputStream(uri);
                 OutputStream out = new FileOutputStream(target)) {
                final byte[] buf = new byte[1 << 16];
                int n;
                while (in != null && (n = in.read(buf)) > 0) out.write(buf, 0, n);
                nativeFilePicked(target.getAbsolutePath());
            } catch (Throwable t) {
                nativeFilePicked(null);
            }
        } else {
            synchronized (exports) {
                exports.add(new PendingExport(target, uri));
            }
            nativeFilePicked(target.getAbsolutePath());
        }
    }

    /**
     * Called about once per second from the native thread. Copies finished temp files to their destinations.
     * RFF gives no "file closed" signal, so a file counts as finished when its size and modification time have not
     * changed for 700 ms. Exports whose temp file never appears are dropped after 24 h (a long video export
     * creates its file only at the end, see VideoWindow).
     */
    public void commitExports() {
        final boolean force = false;
        final long now = System.currentTimeMillis();
        synchronized (exports) {
            for (Iterator<PendingExport> it = exports.iterator(); it.hasNext(); ) {
                final PendingExport p = it.next();
                if (!p.tmp.exists()) {
                    if (now - p.created > 24L * 60 * 60 * 1000L) it.remove(); // long video exports
                    continue;
                }
                final long size = p.tmp.length();
                final long mod = p.tmp.lastModified();
                if (size != p.lastSize || mod != p.lastModified) {
                    p.lastSize = size;
                    p.lastModified = mod;
                    p.stableSince = now;
                    if (!force) continue;
                }
                if (!force && now - p.stableSince < 700) continue;
                if (size == 0) continue;
                try (InputStream in = new FileInputStream(p.tmp);
                     OutputStream out = getContentResolver().openOutputStream(p.dest, "wt")) {
                    final byte[] buf = new byte[1 << 16];
                    int n;
                    while (out != null && (n = in.read(buf)) > 0) out.write(buf, 0, n);
                } catch (Throwable ignored) {
                }
                //noinspection ResultOfMethodCallIgnored
                p.tmp.delete();
                it.remove();
            }
        }
    }
}
