package pl.szymor.abc;

import android.system.Os;
import android.system.OsConstants;
import android.system.StructStat;

import java.io.FileDescriptor;
import java.io.FileInputStream;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.channels.FileChannel;
import java.util.HashMap;
import java.util.Locale;
import java.util.Map;

/**
 * Checks that a picked file is a CD image the native reader
 * (src/discimage.c) can use and that it holds the game: a regular, seekable
 * file with an ISO 9660 volume in one of the same sector layouts (.iso with
 * 2048-byte sectors; raw .mdf/.bin with 2352 or 2448, Mode 1 or Mode 2 XA),
 * and ABC.EXE plus an FRM folder in its root or one folder down (as
 * content_root() in src/main.c accepts).  Reads a few sectors only.
 */
final class DiscImageProbe {
    private static final int SECTOR = 2048;
    private static final int[][] LAYOUTS = {{2048, 0}, {2352, 16}, {2352, 24}, {2448, 16}, {2448, 24}};

    private DiscImageProbe() {}

    private static final class Entry {
        final boolean dir;
        final long lba;
        final long size;

        Entry(boolean dir, long lba, long size) {
            this.dir = dir;
            this.lba = lba;
            this.size = size;
        }
    }

    private final static class Image {
        final FileChannel ch;
        final int raw;
        final int payload;
        final long sectors;

        Image(FileChannel ch, int raw, int payload, long size) {
            this.ch = ch;
            this.raw = raw;
            this.payload = payload;
            this.sectors = size / raw;
        }

        byte[] sector(long lba) throws IOException {
            if (lba < 0 || lba >= sectors)
                throw new IOException("sector past the end");
            return read(ch, lba * raw + payload, SECTOR);
        }
    }

    /** Returns null when the image is usable, otherwise a message for the user. */
    static String check(FileDescriptor fd) {
        try {
            StructStat st = Os.fstat(fd);
            if (!OsConstants.S_ISREG(st.st_mode))
                return "Tego pliku nie da się czytać bezpośrednio. Skopiuj obraz płyty do pamięci telefonu albo zaimportuj folder.";
            // Not closed on purpose: closing the stream would close the
            // descriptor the caller keeps.
            FileChannel ch = new FileInputStream(fd).getChannel();
            Image img = detect(ch, st.st_size);
            if (img == null)
                return "To nie jest obraz płyty CD (.iso, .mdf, .bin) albo ma nieobsługiwany format.";
            byte[] pvd = img.sector(16);
            if (u16(pvd, 128) != SECTOR)
                return "Nieobsługiwany rozmiar bloku w obrazie płyty.";
            Map<String, Entry> root = list(img, u32(pvd, 156 + 2), u32(pvd, 156 + 10));
            if (holdsGame(img, root))
                return null;
            for (Entry e : root.values())
                if (e.dir && holdsGame(img, list(img, e.lba, e.size)))
                    return null;
            return "Na tym obrazie płyty nie ma gry (brak ABC.EXE i folderu FRM).";
        } catch (Exception e) {
            return "Nie udało się odczytać obrazu płyty: " + e.getMessage();
        }
    }

    private static boolean holdsGame(Image img, Map<String, Entry> dir) {
        Entry exe = dir.get("ABC.EXE");
        Entry frm = dir.get("FRM");
        return exe != null && !exe.dir && frm != null && frm.dir;
    }

    private static Image detect(FileChannel ch, long size) throws IOException {
        byte[] sync = {0, (byte) 0xFF, (byte) 0xFF, (byte) 0xFF, (byte) 0xFF, (byte) 0xFF,
                (byte) 0xFF, (byte) 0xFF, (byte) 0xFF, (byte) 0xFF, (byte) 0xFF, 0};
        for (int[] l : LAYOUTS) {
            Image img = new Image(ch, l[0], l[1], size);
            if (img.sectors <= 16)
                continue;
            byte[] s = img.sector(16);
            if (s[0] != 1 || s[1] != 'C' || s[2] != 'D' || s[3] != '0' || s[4] != '0' || s[5] != '1')
                continue;
            if (l[0] != SECTOR) {
                byte[] hdr = read(ch, 16L * l[0], 16);
                boolean ok = true;
                for (int i = 0; i < 12; i++)
                    ok &= hdr[i] == sync[i];
                if (!ok || hdr[15] != (l[1] == 16 ? 1 : 2))
                    continue;
            }
            return img;
        }
        return null;
    }

    /** Directory entries by name: upper case, no ";1", no trailing '.'. */
    private static Map<String, Entry> list(Image img, long lba, long size) throws IOException {
        Map<String, Entry> out = new HashMap<>();
        long nsec = (size + SECTOR - 1) / SECTOR;
        for (long s = 0; s < nsec && s < 64; s++) {
            byte[] sec = img.sector(lba + s);
            int i = 0;
            while (i < SECTOR) {
                int len = sec[i] & 0xFF;
                if (len == 0)
                    break;
                if (len < 34 || i + len > SECTOR || 33 + (sec[i + 32] & 0xFF) > len)
                    throw new IOException("bad directory record");
                int nlen = sec[i + 32] & 0xFF;
                if (!(nlen == 1 && (sec[i + 33] == 0 || sec[i + 33] == 1))) {
                    String name = new String(sec, i + 33, nlen, java.nio.charset.StandardCharsets.ISO_8859_1);
                    int semi = name.indexOf(';');
                    if (semi >= 0)
                        name = name.substring(0, semi);
                    if (name.length() > 1 && name.endsWith("."))
                        name = name.substring(0, name.length() - 1);
                    boolean dir = (sec[i + 25] & 2) != 0;
                    out.put(name.toUpperCase(Locale.ROOT), new Entry(dir, u32(sec, i + 2), u32(sec, i + 10)));
                }
                i += len;
            }
        }
        return out;
    }

    private static byte[] read(FileChannel ch, long pos, int n) throws IOException {
        ByteBuffer buf = ByteBuffer.allocate(n);
        while (buf.hasRemaining()) {
            int got = ch.read(buf, pos + buf.position());
            if (got < 0)
                throw new IOException("unexpected end of file");
        }
        return buf.array();
    }

    private static int u16(byte[] b, int o) {
        return (b[o] & 0xFF) | ((b[o + 1] & 0xFF) << 8);
    }

    private static long u32(byte[] b, int o) {
        return (b[o] & 0xFFL) | ((b[o + 1] & 0xFFL) << 8) | ((b[o + 2] & 0xFFL) << 16) | ((b[o + 3] & 0xFFL) << 24);
    }
}
