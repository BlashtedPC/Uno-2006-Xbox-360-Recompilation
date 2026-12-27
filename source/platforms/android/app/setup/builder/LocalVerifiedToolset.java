package com.blashted.unorecomp.setup;

import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.nio.file.StandardOpenOption;
import java.security.MessageDigest;
import java.util.HashSet;
import java.util.Locale;
import java.util.Set;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;

/** Private plain-data bundle verifier. The digest must be trusted by the APK, never by an intent. */
final class LocalVerifiedToolset implements LocalUnoBuild.VerifiedToolset {
    private static final int MAX_FILES=24000;
    private static final long MAX_ZIP=768L*1024*1024, MAX_EXPANDED=1500L*1024*1024;
    private static final long MAX_MEMBER=256L*1024*1024;

    private final Path root,job;
    private LocalVerifiedToolset(Path root,Path job) {this.root=root;this.job=job;}

    static LocalVerifiedToolset open(Path job,Path zip,String pinnedDigest) throws Exception {
        if (!job.isAbsolute() || !job.toRealPath().equals(job) || !Files.isDirectory(job) ||
            !Files.isRegularFile(zip,LinkOption.NOFOLLOW_LINKS) || !zip.toRealPath().equals(zip) ||
            Files.size(zip)>MAX_ZIP || pinnedDigest==null || !pinnedDigest.matches("[a-f0-9]{64}"))
            throw new IOException("The Android setup toolset is missing or invalid.");
        MessageDigest digest=MessageDigest.getInstance("SHA-256");
        byte[] buffer=new byte[65536]; long count=0;
        try(InputStream in=Files.newInputStream(zip)) {
            for(int n;(n=in.read(buffer))>=0;) {
                if((count+=n)>MAX_ZIP) throw new IOException("The Android toolset download is too large.");
                digest.update(buffer,0,n);
            }
        }
        verifyDigest(digest,pinnedDigest);
        return expandVerified(job,zip,buffer);
    }

    static LocalVerifiedToolset openEmbedded(Path job,InputStream asset,String pinnedDigest) throws Exception {
        if (!job.isAbsolute() || !job.toRealPath().equals(job) || !Files.isDirectory(job) ||
            pinnedDigest==null || !pinnedDigest.matches("[a-f0-9]{64}"))
            throw new IOException("The Android setup toolset is missing or invalid.");
        final Path zip=job.resolve("uno-toolset.zip");
        final MessageDigest digest=MessageDigest.getInstance("SHA-256");
        final byte[] buffer=new byte[65536];
        long count=0;
        try(OutputStream output=Files.newOutputStream(zip,StandardOpenOption.CREATE_NEW)) {
            for(int n;(n=asset.read(buffer))!=-1;) {
                if((count+=n)>MAX_ZIP) throw new IOException("The Android toolset download is too large.");
                output.write(buffer,0,n);
                digest.update(buffer,0,n);
            }
        }
        verifyDigest(digest,pinnedDigest);
        // Verify while streaming into the private immutable build job, before
        // opening the ZIP. No second full archive read just to hash the bytes.
        try {return expandVerified(job,zip,buffer);}
        finally {Files.deleteIfExists(zip);}
    }

    private static void verifyDigest(MessageDigest digest,String pinnedDigest) throws IOException {
        if(!MessageDigest.isEqual(LocalUnoPackage.hex(digest.digest()).getBytes(java.nio.charset.StandardCharsets.US_ASCII),
                                  pinnedDigest.getBytes(java.nio.charset.StandardCharsets.US_ASCII)))
            throw new IOException("The Android toolset download did not match this release.");
    }

    private static LocalVerifiedToolset expandVerified(Path job,Path zip,byte[] buffer) throws IOException {
        Path root=Files.createDirectory(job.resolve("verified-toolset"));
        Set<String> seen=new HashSet<>();
        long expanded=0;
        try(ZipFile bundle=new ZipFile(zip.toFile())) {
            if (bundle.size()>MAX_FILES) throw new IOException("Too many Android setup toolset files.");
            for(var items=bundle.entries();items.hasMoreElements();) {
                ZipEntry item=items.nextElement();
                String name=item.getName();
                long size=item.getSize();
                if(item.isDirectory() || !validMember(name) || !seen.add(name.toLowerCase(Locale.ROOT))
                    || size<0 || size>MAX_MEMBER || (expanded+=size)>MAX_EXPANDED)
                    throw new IOException("Unexpected Android toolset member.");
                Path out=root.resolve(name).normalize();
                if(!out.startsWith(root)) throw new IOException("Unsafe toolset path.");
                Files.createDirectories(out.getParent());
                try(InputStream in=bundle.getInputStream(item);
                    OutputStream dst=Files.newOutputStream(out,StandardOpenOption.CREATE_NEW)) {
                    long bytes=0;
                    for(int n;(n=in.read(buffer))>=0;) {
                        if((bytes+=n)>size) throw new IOException("The Android toolset expanded beyond its declared size.");
                        dst.write(buffer,0,n);
                    }
                    if(bytes!=size) throw new IOException("The Android toolset archive is incomplete.");
                }
            }
        }
        for(String required:new String[]{"port/uno_2006_tu5_manifest.toml","port/uno_2006_tu5_functions.toml",
            "build/rexglue-sdk/out/android-arm64/librexruntime.so","runtime/include",
            "sysroot/usr/include/stdint.h","resource/include/stddef.h",
            "shell/uno-app-shell.zip","plan/uno-tu5-arm64-plan.json","package-libs/libc++_shared.so"})
            if(!Files.exists(root.resolve(required),LinkOption.NOFOLLOW_LINKS))
                throw new IOException("The Android toolset is missing required inputs.");
        return new LocalVerifiedToolset(root,job);
    }

    static boolean validMember(String name) {
        if(name==null || name.length()>360 ||
            !name.matches("(port|runtime|build|sysroot|resource|shell|plan|package-libs)/[A-Za-z0-9_.+-]+(?:/[A-Za-z0-9_.+-]+)*"))
            return false;
        for(String part:name.split("/")) if(part.startsWith(".")) return false;
        String lower=name.toLowerCase(Locale.ROOT);
        return !lower.startsWith("port/generated/default/") &&
            !lower.endsWith(".apk") && !lower.endsWith(".xex") && !lower.endsWith(".xexp") &&
            !lower.endsWith(".xzp") && !lower.endsWith(".exe") && !lower.endsWith(".dex");
    }

    private static Path stage(Path from,Path to) throws IOException {
        if (Files.exists(to,LinkOption.NOFOLLOW_LINKS)) throw new IOException("UNO needs an empty build job.");
        return Files.move(from,to,StandardCopyOption.ATOMIC_MOVE);
    }
    @Override public Path stagePortTemplate(Path ownedJob) throws Exception {
        if(!ownedJob.equals(job.resolve("owned"))) throw new IOException("Incorrect private UNO stage.");
        return stage(root.resolve("port"),ownedJob.resolve("port"));
    }
    @Override public Path prepareBuildHome(Path destJob) throws Exception {
        if(!destJob.equals(job)) throw new IOException("Incorrect private build stage.");
        return stage(root.resolve("build"),job.resolve("build"));
    }
    @Override public Path runtimeSourceRoot(){return root.resolve("runtime");}
    @Override public Path sysroot(){return root.resolve("sysroot");}
    @Override public Path resourceDirectory(){return root.resolve("resource");}
    @Override public Path neutralShell(){return root.resolve("shell/uno-app-shell.zip");}
    @Override public byte[] readPinnedCompilePlan() throws Exception {
        Path path=root.resolve("plan/uno-tu5-arm64-plan.json");
        if(Files.size(path)>1024*1024) throw new IOException("The UNO build plan is too large.");
        return Files.readAllBytes(path);
    }
    @Override public Path collectLibraries(Path generatedGame,Path destJob) throws Exception {
        if(!destJob.equals(job) || !generatedGame.equals(job.resolve("build/libuno_2006.so")) ||
            !Files.isRegularFile(generatedGame,LinkOption.NOFOLLOW_LINKS))
            throw new IOException("Only the local UNO build can be packaged.");
        Path libs=root.resolve("package-libs");
        Files.copy(generatedGame,libs.resolve("libuno_2006.so"));
        return libs;
    }
}
