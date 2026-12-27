package com.blashted.unorecomp.android;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.LinkOption;
import java.nio.file.StandardCopyOption;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.ArrayList;
import java.util.Comparator;
import java.util.HashSet;
import java.util.Locale;
import java.util.regex.Pattern;

// This imports only the player's own private APK data, never from a service.
final class OwnedContent {
    interface Assets { InputStream open(String name) throws IOException; }
    private static final long MAX = 256L * 1024 * 1024;
    private static final String PREFIX = "uno-owned/";
    private static final Pattern NAME = Pattern.compile("(game|update)/(?:[A-Za-z0-9_.() -]{1,80}/){0,5}[A-Za-z0-9_.() -]{1,100}");
    private static final Pattern HASH = Pattern.compile("[a-f0-9]{64}");

    private static MessageDigest digest() {
        try { return MessageDigest.getInstance("SHA-256"); }
        catch (NoSuchAlgorithmException e) { throw new IllegalStateException(e); }
    }

    private static String hex(byte[] data) {
        final char[] result = new char[data.length * 2];
        final String digits = "0123456789abcdef";
        for (int i=0; i<data.length; i++) {
            int value=data[i]&255;
            result[2*i]=digits.charAt(value>>>4);
            result[2*i+1]=digits.charAt(value&15);
        }
        return new String(result);
    }

    static String prepare(Path home, Assets assets) throws IOException {
        final byte[] manifest;
        try (InputStream in=assets.open(PREFIX+"manifest.tsv")) {
            final ByteArrayOutputStream out=new ByteArrayOutputStream();
            byte[] b=new byte[8192];
            int n;
            while ((n=in.read(b))!=-1) {
                if (out.size()+n>180000) throw new IOException("UNO content index is too large.");
                out.write(b,0,n);
            }
            manifest=out.toByteArray();
        }
        final String identity=hex(digest().digest(manifest));
        Files.createDirectories(home);
        final Path installs=home.toRealPath().resolve("installs");
        Files.createDirectories(installs);
        if (!Files.isDirectory(installs,LinkOption.NOFOLLOW_LINKS) || !installs.toRealPath().equals(installs))
            throw new IOException("The private UNO install directory is invalid.");
        final Path current=installs.resolve(identity);
        final Path receipt=current.resolve(".complete");
        final ArrayList<String[]> rows=new ArrayList<>();
        final HashSet<String> seen=new HashSet<>();
        long total=0;
        for (String line:new String(manifest,StandardCharsets.US_ASCII).split("\n")) {
            String[] parts=line.split("\t",-1);
            if (parts.length!=3 || !HASH.matcher(parts[0]).matches() || !NAME.matcher(parts[2]).matches()
                || parts[2].contains("/.") || parts[2].contains("./") || parts[2].contains(" /") || parts[2].endsWith(".") || parts[2].endsWith(" ")
                || !seen.add(parts[2].toLowerCase(Locale.ROOT)) || rows.size()>=1024)
                throw new IOException("Invalid UNO content index.");
            final long size=size(parts[1]);
            if (size<=0 || size>MAX || total>MAX-size) throw new IOException("UNO content index is too large.");
            total+=size;
            rows.add(parts);
        }
        if (!seen.contains("game/default.xex") || !seen.contains("game/default.xexp")
            || !seen.contains("game/uno.xzp") || !seen.contains("update/default.xexp")
            || !seen.contains("update/uno.xzp"))
            throw new IOException("Base UNO and Title Update 5 are required.");
        // A prior run can leave a partial or changed private asset snapshot.
        // Validate it before reuse and rebuild it from the signed APK if needed.
        if (completeSnapshot(current,receipt,identity,rows)) return identity;
        if (Files.exists(current,LinkOption.NOFOLLOW_LINKS) &&
            (!Files.isDirectory(current,LinkOption.NOFOLLOW_LINKS) || !current.toRealPath().equals(current)))
            throw new IOException("The private UNO content directory is invalid.");
        final Path stage=Files.createTempDirectory(installs,".prepare-");
        try {
            byte[] buf=new byte[128*1024];
            for (String[] row:rows) {
                Path target=stage.resolve(row[2]);
                Files.createDirectories(target.getParent());
                final long want=size(row[1]);
                long count=0;
                final MessageDigest hash=digest();
                try (InputStream input=assets.open(PREFIX+row[2]); OutputStream output=Files.newOutputStream(target)) {
                    int read;
                    while ((read=input.read(buf))!=-1) {
                        count+=read;
                        if (count>want) throw new IOException("Wrong UNO content size.");
                        hash.update(buf,0,read);
                        output.write(buf,0,read);
                    }
                }
                if (count!=want || !row[0].equals(hex(hash.digest()))) throw new IOException("UNO content hash check failed.");
            }
            Files.write(stage.resolve(".complete"),identity.getBytes(StandardCharsets.US_ASCII));
            // Swap only the generated install snapshot, never settings, saves
            // or imports. Do not retire the old snapshot until the new copy
            // has passed every length and SHA-256 check.
            installSnapshot(stage,current);
            return identity;
        } finally {
            removePrivateTree(stage);
        }
    }

    private static boolean completeSnapshot(Path current,Path receipt,String identity,
                                            ArrayList<String[]> rows) throws IOException {
        if (!Files.isDirectory(current,LinkOption.NOFOLLOW_LINKS) ||
            !Files.isRegularFile(receipt,LinkOption.NOFOLLOW_LINKS) || Files.size(receipt)!=64 ||
            !identity.equals(new String(Files.readAllBytes(receipt),StandardCharsets.US_ASCII))) return false;
        final byte[] buffer=new byte[128*1024];
        for (String[] row:rows) {
            Path p=current.resolve(row[2]);
            final long wanted=size(row[1]);
            if (!Files.isRegularFile(p,LinkOption.NOFOLLOW_LINKS) || Files.size(p)!=wanted ||
                !p.toRealPath().equals(p)) return false;
            // A same-length corrupt snapshot is not a valid cached install.
            final MessageDigest hash=digest();
            long got=0;
            try(InputStream input=Files.newInputStream(p,LinkOption.NOFOLLOW_LINKS)) {
                int n;
                while ((n=input.read(buffer))!=-1) {
                    got+=n;
                    if (got>wanted) return false;
                    hash.update(buffer,0,n);
                }
            }
            if(got!=wanted || !row[0].equals(hex(hash.digest()))) return false;
        }
        return true;
    }

    private static void installSnapshot(Path stage,Path current) throws IOException {
        if (!Files.exists(current,LinkOption.NOFOLLOW_LINKS)) {
            Files.move(stage,current,StandardCopyOption.ATOMIC_MOVE);
            return;
        }
        Path retired=Files.createTempDirectory(current.getParent(),".obsolete-owned-");
        Path previous=retired.resolve("previous");
        boolean installed=false;
        try {
            Files.move(current,previous,StandardCopyOption.ATOMIC_MOVE);
            try {
                Files.move(stage,current,StandardCopyOption.ATOMIC_MOVE);
                installed=true;
            } catch(IOException failure) {
                try { Files.move(previous,current,StandardCopyOption.ATOMIC_MOVE); }
                catch(IOException restore) { failure.addSuppressed(restore); }
                throw failure;
            }
        } finally {
            if (installed || !Files.exists(previous,LinkOption.NOFOLLOW_LINKS))
                removePrivateTree(retired);
        }
    }
    private static void removePrivateTree(Path tree) {
        if (!Files.isDirectory(tree,LinkOption.NOFOLLOW_LINKS)) return;
        // Only freshly allocated .prepare / .obsolete-owned children are
        // passed here. Files.walk never follows symlinks by default.
        try (java.util.stream.Stream<Path> paths=Files.walk(tree)) {
            for (Path path : paths.sorted(Comparator.reverseOrder()).toArray(Path[]::new))
                Files.deleteIfExists(path);
        } catch(IOException ignored) { /* A verified replacement still boots. */ }
    }

    private static long size(String s) throws IOException {
        if (!s.matches("[1-9][0-9]{0,9}")) throw new IOException("Invalid UNO content size.");
        return Long.parseLong(s);
    }
}

