package com.blashted.unorecomp.android;

import java.io.BufferedInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.LinkOption;
import java.nio.file.StandardCopyOption;
import java.util.Locale;
import java.util.Map;
import java.util.HashSet;
import java.util.Comparator;

final class PlayerImport {
    private static final long MB=1024L*1024;
    static String folder(int kind) throws IOException {
        if (kind==1) return "DLC/Mods";
        if (kind==2) return "Music";
        if (kind==3) return "Avatars";
        throw new IOException("Unrecognized UNO import.");
    }

    private static boolean bytesAt(byte[] b,int at,String s) {
        if (at+s.length()>b.length) return false;
        for (int i=0;i<s.length();++i) if ((byte)s.charAt(i)!=b[at+i]) return false;
        return true;
    }

    // Keep proprietary content on the device and never overwrite a prior import.
    static synchronized void add(Path home,int kind,String name,InputStream original) throws IOException {
        if (name==null || !name.matches("[\\p{L}\\p{N}][\\p{L}\\p{N} ._()&+'-]{0,110}")
            || name.endsWith(".") || name.endsWith(" ")
            || name.equalsIgnoreCase("dlc-selection.txt") || name.toLowerCase(Locale.ROOT).startsWith("dlc-selection.txt."))
            throw new IOException("Rename this file with a short filename and try again.");
        Path dest=home.resolve(folder(kind));
        Files.createDirectories(dest);
        Path target=dest.resolve(name);
        if (Files.exists(target,LinkOption.NOFOLLOW_LINKS)) throw new IOException("UNO already has a file by that name.");
        final long limit=(kind==3?64:256)*MB;
        try (BufferedInputStream input=new BufferedInputStream(original)) {
            final byte[] head=new byte[12];
            int used=0,n;
            while (used<head.length && (n=input.read(head,used,head.length-used))>0) used+=n;
            String lower=name.toLowerCase(Locale.ROOT);
            boolean valid=used==12 &&
                (kind==1?(bytesAt(head,0,"LIVE")||bytesAt(head,0,"PIRS")||bytesAt(head,0,"CON ")):
                 kind==2?(lower.endsWith(".wav")&&bytesAt(head,0,"RIFF")&&bytesAt(head,8,"WAVE")):
                         (lower.endsWith(".glb")&&bytesAt(head,0,"glTF")));
            if (!valid) throw new IOException("This file does not match the selected UNO content type.");
            final Path incoming=home.resolve(".incoming");
            Files.createDirectories(incoming);
            final Path scratch=Files.createTempFile(incoming,".import-",".tmp");
            try {
                try (OutputStream out=Files.newOutputStream(scratch)) {
                    out.write(head);
                    byte[] buf=new byte[128*1024];
                    long length=head.length;
                    while ((n=input.read(buf))!=-1) {
                        length+=n;
                        if (length>limit) throw new IOException("The selected file is too large.");
                        out.write(buf,0,n);
                    }
                }
                if (Files.exists(target,LinkOption.NOFOLLOW_LINKS))
                    throw new IOException("UNO already has a file by that name.");
                Files.move(scratch,target,StandardCopyOption.ATOMIC_MOVE);
            } finally { Files.deleteIfExists(scratch); }
        }
    }

    interface DeckFile { InputStream open() throws IOException; }

    // UNO's playlist scanner expects one user-selected folder per playlist.
    // All imports commit as a directory, never mix a failed import into a
    // previously installed playlist, and never copy non-WAV files.
    static synchronized void addPlaylist(Path home,String name,Map<String,DeckFile> files) throws IOException {
        if (name==null || !name.matches("[\\p{L}\\p{N}][\\p{L}\\p{N} ._()&+'-]{0,90}")
            || name.endsWith(".") || name.endsWith(" "))
            throw new IOException("Rename the playlist folder with a short name and try again.");
        if (files.isEmpty() || files.size()>64) throw new IOException("Choose a folder with 1 to 64 WAV tracks.");
        Path playlists=home.resolve("Music").resolve("Playlists");
        Files.createDirectories(playlists);
        Path target=playlists.resolve(name);
        // Titles are portable: do not install two names differing only by case.
        try (java.nio.file.DirectoryStream<Path> children=Files.newDirectoryStream(playlists)) {
            for (Path child:children)
                if (child.getFileName().toString().equalsIgnoreCase(name)) throw new IOException("This playlist is already installed.");
        }
        final Path incoming=home.resolve(".incoming");
        Files.createDirectories(incoming);
        final Path scratch=Files.createTempDirectory(incoming,".playlist-");
        final HashSet<String> used=new HashSet<>();
        try {
            long total=0;
            for (Map.Entry<String,DeckFile> e:files.entrySet()) {
                final String leaf=e.getKey();
                if (leaf==null || !leaf.toLowerCase(Locale.ROOT).endsWith(".wav")) continue;
                if (!leaf.matches("[\\p{L}\\p{N}][\\p{L}\\p{N} ._()&+'-]{0,110}")
                    || !used.add(leaf.toLowerCase(Locale.ROOT)))
                    throw new IOException("Invalid or duplicate WAV filename.");
                try (InputStream original=e.getValue().open();BufferedInputStream input=new BufferedInputStream(original)) {
                    final byte[] head=new byte[12];
                    int usedHead=0,n;
                    while (usedHead<head.length && (n=input.read(head,usedHead,head.length-usedHead))>0) usedHead+=n;
                    if (usedHead!=12 || !bytesAt(head,0,"RIFF") || !bytesAt(head,8,"WAVE"))
                        throw new IOException("A selected track is not a WAV file.");
                    try (OutputStream out=Files.newOutputStream(scratch.resolve(leaf))) {
                        out.write(head);
                        long length=head.length; total+=head.length;
                        byte[] buf=new byte[128*1024];
                        while ((n=input.read(buf))!=-1) {
                            length+=n; total+=n;
                            if (length>256*MB || total>1024*MB) throw new IOException("Playlist exceeds the track or 1 GB folder limit.");
                            out.write(buf,0,n);
                        }
                    }
                }
            }
            if (used.isEmpty()) throw new IOException("Choose a folder containing WAV tracks.");
            if (Files.exists(target,LinkOption.NOFOLLOW_LINKS)) throw new IOException("This playlist is already installed.");
            Files.move(scratch,target,StandardCopyOption.ATOMIC_MOVE);
        } finally {
            if (Files.exists(scratch,LinkOption.NOFOLLOW_LINKS)) {
                try (java.util.stream.Stream<Path> paths=Files.walk(scratch)) {
                    for (Path path:paths.sorted(Comparator.reverseOrder()).toArray(Path[]::new)) Files.deleteIfExists(path);
                }
            }
        }
    }

    static synchronized void addDeck(Path home,String name,Map<String,DeckFile> files) throws IOException {
        if (name==null || !name.matches("[\\p{L}\\p{N}][\\p{L}\\p{N} ._()&+'-]{0,90}")
            || name.endsWith(".") || name.endsWith(" ") || name.toLowerCase(Locale.ROOT).startsWith("dlc-selection"))
            throw new IOException("Rename this deck folder with a short name and try again.");
        if (files.size()>64) throw new IOException("Too many files in the deck.");
        Path dlc=home.resolve("DLC").resolve("Mods");
        Files.createDirectories(dlc);
        Path target=dlc.resolve(name);
        if (Files.exists(target,LinkOption.NOFOLLOW_LINKS)) throw new IOException("This deck is already installed.");
        final Path incoming=home.resolve(".incoming");
        Files.createDirectories(incoming);
        final Path scratch=Files.createTempDirectory(incoming,".deck-");
        final HashSet<String> used=new HashSet<>();
        try {
            long total=0;
            for (Map.Entry<String,DeckFile> entry:files.entrySet()) {
                String filename=entry.getKey();
                if (filename==null) continue;
                switch(filename.toLowerCase(Locale.ROOT)) {
                    case "unotheme.xml": filename="UnoTheme.xml"; break;
                    case "unotheme.png": filename="UnoTheme.png"; break;
                    case "unotheme.xzp": filename="UnoTheme.xzp"; break;
                    case "intro.xma": filename="Intro.xma"; break;
                    case "loop.xma": filename="Loop.xma"; break;
                    default:
                        if (!filename.matches("(?i)[a-z0-9_][a-z0-9_ .-]{0,105}\\.swf"))
                            continue;
                }
                if (!used.add(filename.toLowerCase(Locale.ROOT)))
                    throw new IOException("Duplicate deck filename.");
                long length=0;
                byte[] buf=new byte[128*1024];
                try (InputStream input=entry.getValue().open();
                     OutputStream out=Files.newOutputStream(scratch.resolve(filename))) {
                    int read;
                    while ((read=input.read(buf))!=-1) {
                        total+=read;
                        length+=read;
                        if (total>256*MB) throw new IOException("The deck is too large.");
                        out.write(buf,0,read);
                    }
                }
                if (length==0) throw new IOException("An empty deck asset was selected.");
            }
            if (!used.contains("unotheme.xml") || !used.contains("unotheme.png") ||
                !used.contains("unotheme.xzp") || used.stream().noneMatch(n -> n.endsWith(".swf")))
                throw new IOException("Missing theme files. Choose the unpacked deck folder.");
            if (Files.exists(target,LinkOption.NOFOLLOW_LINKS)) throw new IOException("This deck is already installed.");
            Files.move(scratch,target,StandardCopyOption.ATOMIC_MOVE);
        } finally {
            if (Files.exists(scratch,LinkOption.NOFOLLOW_LINKS)) {
                try (java.util.stream.Stream<Path> paths=Files.walk(scratch)) {
                    for (Path path:paths.sorted(Comparator.reverseOrder()).toArray(Path[]::new))
                        Files.deleteIfExists(path);
                }
            }
        }
    }
}

