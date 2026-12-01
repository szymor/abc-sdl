package pl.szymor.abc;

import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.UriPermission;
import android.content.res.AssetManager;
import android.net.Uri;
import android.os.ParcelFileDescriptor;

import java.io.BufferedInputStream;
import java.io.BufferedOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;

/** Locations and simple state for the user-supplied game data. */
final class ContentStore {
    static final String PREFS = "abc";
    static final String KEY_ABC = "abc_root";
    static final String KEY_IMPORTED_AT = "imported_at";
    static final String KEY_FRM_COUNT = "frm_count";
    static final String KEY_BYTES = "bytes";
    static final String KEY_IMAGE_URI = "image_uri";
    static final String KEY_IMAGE_NAME = "image_name";

    /** The picked CD image, opened once per process (see imageFd()). */
    private static int imageFd = -1;
    private static String imageFdUri;

    private ContentStore() {}

    static File baseDir(Context context) {
        File internal = context.getFilesDir();
        File external = context.getExternalFilesDir(null);
        // App-specific external storage is the normal import target.  A
        // developer can also push a test tree into internal storage with
        // `adb shell run-as ...`; use it only when external has no data.
        if (external != null && new File(external, "abc/FRM").isDirectory()) {
            return external;
        }
        if (new File(internal, "abc/FRM").isDirectory()) {
            return internal;
        }
        return external != null ? external : internal;
    }

    static File abcDir(Context context) {
        return new File(baseDir(context), "abc");
    }

    static File addonDir(Context context) {
        return new File(baseDir(context), "addon");
    }

    static File stagingAbc(Context context) {
        return new File(baseDir(context), "abc.importing");
    }

    static File backupAbc(Context context) {
        return new File(baseDir(context), "abc.old");
    }

    /**
     * What the engine gets as --data: the picked CD image as an open
     * descriptor ("/proc/self/fd/N", read in place by src/discimage.c; no
     * copy), else the imported folder.  Null when the image is chosen but
     * can no longer be opened and there is no imported folder.
     */
    static String dataRoot(Context context) {
        if (imageUri(context) != null) {
            int fd = imageFd(context);
            if (fd >= 0)
                return "/proc/self/fd/" + fd;
        }
        return hasImportedFolder(context) ? abcDir(context).getAbsolutePath() : null;
    }

    static Uri imageUri(Context context) {
        String s = context.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
                .getString(KEY_IMAGE_URI, null);
        return s == null ? null : Uri.parse(s);
    }

    static String imageName(Context context) {
        return context.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
                .getString(KEY_IMAGE_NAME, "?");
    }

    /** The image is chosen and the app still holds read permission for it. */
    static boolean hasImage(Context context) {
        Uri uri = imageUri(context);
        if (uri == null)
            return false;
        for (UriPermission p : context.getContentResolver().getPersistedUriPermissions())
            if (p.isReadPermission() && p.getUri().equals(uri))
                return true;
        return false;
    }

    static void saveImage(Context context, Uri uri, String name) {
        Uri old = imageUri(context);
        if (old != null && !old.equals(uri))
            releasePermission(context, old);
        context.getSharedPreferences(PREFS, Context.MODE_PRIVATE).edit()
                .putString(KEY_IMAGE_URI, uri.toString())
                .putString(KEY_IMAGE_NAME, name)
                .apply();
    }

    static void clearImage(Context context) {
        Uri old = imageUri(context);
        if (old != null)
            releasePermission(context, old);
        context.getSharedPreferences(PREFS, Context.MODE_PRIVATE).edit()
                .remove(KEY_IMAGE_URI).remove(KEY_IMAGE_NAME).apply();
    }

    private static void releasePermission(Context context, Uri uri) {
        try {
            context.getContentResolver().releasePersistableUriPermission(uri,
                    Intent.FLAG_GRANT_READ_URI_PERMISSION);
        } catch (Exception ignored) {
        }
    }

    /**
     * Open the chosen image read-only and keep the descriptor for the life
     * of the process: the native engine reads through it (src/util.c
     * image_fopen).  -1 if it cannot be opened or no longer holds the game.
     */
    static synchronized int imageFd(Context context) {
        Uri uri = imageUri(context);
        if (uri == null)
            return -1;
        if (imageFd >= 0 && uri.toString().equals(imageFdUri))
            return imageFd;
        try {
            ParcelFileDescriptor pfd = context.getContentResolver().openFileDescriptor(uri, "r");
            if (pfd == null)
                return -1;
            if (DiscImageProbe.check(pfd.getFileDescriptor()) != null) {
                pfd.close();
                return -1;
            }
            imageFd = pfd.detachFd();
            imageFdUri = uri.toString();
            return imageFd;
        } catch (Exception e) {
            return -1;
        }
    }

    static String addonRoot(Context context) {
        return addonDir(context).getAbsolutePath();
    }

    /** Game data is available: a usable picked image or an imported folder. */
    static boolean hasContent(Context context) {
        return (hasImage(context) && imageFd(context) >= 0) || hasImportedFolder(context);
    }

    static boolean hasImportedFolder(Context context) {
        File frm = new File(abcDir(context), "FRM");
        File[] files = frm.listFiles();
        if (files == null || files.length == 0) {
            return false;
        }
        for (File f : files) {
            if (f.isFile() && f.getName().toLowerCase(java.util.Locale.ROOT).endsWith(".frm")) {
                return true;
            }
        }
        return false;
    }

    static int countFrm(Context context) {
        return countFilesWithSuffix(new File(abcDir(context), "FRM"), ".frm");
    }

    static int countFilesWithSuffix(File dir, String suffix) {
        if (dir == null || !dir.isDirectory()) {
            return 0;
        }
        File[] files = dir.listFiles();
        if (files == null) {
            return 0;
        }
        int count = 0;
        for (File f : files) {
            if (f.isFile() && f.getName().toLowerCase(java.util.Locale.ROOT).endsWith(suffix)) {
                count++;
            }
        }
        return count;
    }

    static long treeSize(File file) {
        if (file == null || !file.exists()) {
            return 0;
        }
        if (file.isFile()) {
            return file.length();
        }
        File[] children = file.listFiles();
        if (children == null) {
            return 0;
        }
        long size = 0;
        for (File child : children) {
            size += treeSize(child);
        }
        return size;
    }

    static void writeText(File file, String text) throws java.io.IOException {
        try (java.io.FileOutputStream out = new java.io.FileOutputStream(file)) {
            out.write(text.getBytes(java.nio.charset.StandardCharsets.UTF_8));
        }
    }

    static void saveImported(Context context, int frmCount, long bytes) {
        SharedPreferences prefs = context.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
        prefs.edit()
                .putString(KEY_ABC, dataRoot(context))
                .putLong(KEY_IMPORTED_AT, System.currentTimeMillis())
                .putInt(KEY_FRM_COUNT, frmCount)
                .putLong(KEY_BYTES, bytes)
                .apply();
    }

    static String describe(Context context) {
        if (hasImage(context) && imageFd(context) >= 0)
            return "Obraz płyty: " + imageName(context) + " (czytany bezpośrednio, bez kopiowania)";
        int frm = countFrm(context);
        long bytes = treeSize(abcDir(context)) + treeSize(addonDir(context));
        return "FRM: " + frm + " • " + String.format(java.util.Locale.ROOT, "%.1f MB", bytes / (1024.0 * 1024.0));
    }

    static void deleteRecursive(File file) {
        if (file == null || !file.exists()) {
            return;
        }
        if (file.isDirectory()) {
            File[] children = file.listFiles();
            if (children != null) {
                for (File child : children) {
                    deleteRecursive(child);
                }
            }
        }
        //noinspection ResultOfMethodCallIgnored
        file.delete();
    }

    /**
     * The add-on tree bundled in the APK holds only project-made files, never
     * game data.  Replace the private copy completely so files dropped from
     * the APK (older builds shipped MIDI renders and disc-derived artwork)
     * are removed on upgrade.
     */
    static void ensureBundledAddon(Context context) {
        File dest = addonDir(context);
        deleteRecursive(dest);
        if (!dest.exists() && !dest.mkdirs()) {
            return;
        }
        copyAssetTree(context, "addon", dest);
    }

    private static void copyAssetTree(Context context, String assetPath, File dest) {
        AssetManager assets = context.getAssets();
        try {
            String[] children = assets.list(assetPath);
            if (children == null || children.length == 0) {
                File file = dest;
                try (InputStream in = assets.open(assetPath);
                     BufferedInputStream bin = new BufferedInputStream(in, 65536);
                     FileOutputStream fos = new FileOutputStream(file);
                     BufferedOutputStream bout = new BufferedOutputStream(fos, 65536)) {
                    byte[] buffer = new byte[65536];
                    int n;
                    while ((n = bin.read(buffer)) > 0) {
                        bout.write(buffer, 0, n);
                    }
                }
                return;
            }
            if (!dest.exists() && !dest.mkdirs()) {
                return;
            }
            for (String child : children) {
                copyAssetTree(context, assetPath + "/" + child, new File(dest, child));
            }
        } catch (IOException ignored) {
        }
    }

    static void removeContent(Context context) {
        clearImage(context);
        deleteRecursive(abcDir(context));
        deleteRecursive(addonDir(context));
        File internal = context.getFilesDir();
        deleteRecursive(new File(internal, "abc"));
        deleteRecursive(new File(internal, "addon"));
        deleteRecursive(stagingAbc(context));
        deleteRecursive(backupAbc(context));
        context.getSharedPreferences(PREFS, Context.MODE_PRIVATE).edit().clear().apply();
    }
}
