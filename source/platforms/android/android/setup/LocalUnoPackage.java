package com.blashted.unorecomp.setup;

import java.io.BufferedOutputStream;
import java.io.ByteArrayInputStream;
import java.io.FilterOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.Path;
import java.nio.file.StandardOpenOption;
import java.security.MessageDigest;
import java.util.HashSet;
import java.util.Locale;
import java.util.Set;
import java.util.zip.CRC32;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;
import java.util.zip.ZipOutputStream;

/** Local package assembly for the player, never used to make a public release APK. */
final class LocalUnoPackage {
    private static final long MAX_CONTENT=256L*1024*1024;
    private static final String ANDROID_SHELL="d2f3fb0e488455acdfccd4a639cae8d97a546520b7ef293d663219a1d075e616";
    private static final String PRIVATE_QA_SHELL="7419c26a50237833e36bd4fdfdf09552f26e214a4824407a0008b6b43121dd62";
    private static final String PREFIX="assets/uno-owned/";
    private static final Set<String> MANDATORY=Set.of("AndroidManifest.xml","classes.dex","assets/recomplauncher.json");
    private static final Set<String> LIBS=Set.of("libSDL3.so","libc++_shared.so","librexapp.so","librexapu-sdl3.so","librexapu.so","librexbase.so","librexfilesystem.so","librexgpu-xenos-null.so","librexgpu-xenos-vulkan.so","librexgpu.so","librexhid-sdl3.so","librexhid.so","librexkernel.so","librexppc.so","librexui-sdl3.so","librexui.so","librexxam.so","librexxbdm.so","libuno_android_xr.so","libopenxr_loader.so","libuno_discord_provider.so","libdiscord_partner_sdk.so","libuno_2006.so");
    private LocalUnoPackage() {}

    static void verifyShell(Path template,String pinnedShell) throws Exception {
        if (!Files.isRegularFile(template,LinkOption.NOFOLLOW_LINKS) ||
            !template.toRealPath().equals(template) || Files.size(template)>24L*1024*1024)
            throw new IOException("Missing neutral Android app shell.");
        try (InputStream in=Files.newInputStream(template)) {
            String pin=hex(scan(in,24L*1024*1024).hash);
            final boolean match=pinnedShell.isEmpty() ? ANDROID_SHELL.equals(pin) || PRIVATE_QA_SHELL.equals(pin)
                : pinnedShell.matches("[a-f0-9]{64}") && MessageDigest.isEqual(
                    pinnedShell.getBytes(java.nio.charset.StandardCharsets.US_ASCII),
                    pin.getBytes(java.nio.charset.StandardCharsets.US_ASCII));
            if (!match) throw new IOException("The Android app shell doesn't match this build.");
        }
    }

    static void assemble(Path job,Path template,Path owned,Path libs,String pinnedShell) throws Exception {
        LocalUnoInputs.verify(owned);
        verifyShell(template,pinnedShell);
        Path output=job.resolve("UNO-unsigned.apk");
        boolean created=false, valid=false;
        try {
            OutputStream file=Files.newOutputStream(output,StandardOpenOption.CREATE_NEW);
            created=true;
            try(Counting counted=new Counting(new BufferedOutputStream(file));ZipOutputStream zip=new ZipOutputStream(counted);
                ZipFile shell=new ZipFile(template.toFile())) {
                Set<String> seen=new HashSet<>(), required=new HashSet<>();
                long shellBytes=0;
                if(shell.size()>512) throw new IOException("Unexpected app shell inventory.");
                for(var entries=shell.entries();entries.hasMoreElements();) {
                    ZipEntry e=entries.nextElement();
                    String name=e.getName();
                    long size=e.getSize();
                    if(e.isDirectory() || size<=0 || (shellBytes+=size)>24L*1024*1024 ||
                        !seen.add(name.toLowerCase(Locale.ROOT)) || !safeParts(name) ||
                        !(MANDATORY.contains(name) || name.matches("classes[2-9][0-9]*\\.dex|resources\\.arsc|res/[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+")))
                        throw new IOException("Unexpected app shell file.");
                    if(MANDATORY.contains(name)) required.add(name);
                    try(InputStream in=shell.getInputStream(e)) { stored(zip,counted,name,in,size,e.getCrc(),4); }
                }
                if(!required.equals(MANDATORY)) throw new IOException("Incomplete Android app shell.");
                for(String name:new java.util.TreeSet<>(LIBS)) {
                    Path lib=libs.resolve(name);
                    if (!Files.isRegularFile(lib,LinkOption.NOFOLLOW_LINKS) || !lib.toRealPath().equals(lib))
                        throw new IOException("Missing Android native library.");
                    Scan info;
                    try(InputStream in=Files.newInputStream(lib)){info=scan(in,256L*1024*1024);}
                    try(InputStream in=Files.newInputStream(lib)) {
                        stored(zip,counted,"lib/arm64-v8a/"+name,in,info.size,info.crc,16384);
                    }
                }
                addContent(zip,owned);
            }
            SetupFiles.checkApk(output);
            valid=true;
        } finally {
            if(created && !valid) Files.deleteIfExists(output);
        }
    }

    private static void addContent(ZipOutputStream zip,Path root) throws Exception {
        long total=0;
        Set<String> names=new HashSet<>();
        StringBuilder index=new StringBuilder();
        for(String folder:new String[]{"game","update"}) {
            final Path tree=root.resolve(folder);
            try(var files=Files.walk(tree)) {
                var it=files.sorted().iterator();
                while(it.hasNext()) {
                    Path path=it.next();
                    if(Files.isDirectory(path,LinkOption.NOFOLLOW_LINKS)) continue;
                    String name=root.relativize(path).toString().replace('\\','/');
                    if(!Files.isRegularFile(path,LinkOption.NOFOLLOW_LINKS) || !safeParts(name)
                        || !name.matches("(game|update)/(?:[A-Za-z0-9_.() -]{1,80}/){0,5}[A-Za-z0-9_.() -]{1,100}")
                        || !name.toLowerCase(Locale.ROOT).matches(".*\\.(?:xex|xexp|xzp|swf|anim|png|xma|ttf|xml)")
                        || !names.add(name.toLowerCase(Locale.ROOT)) || names.size()>1024)
                        throw new IOException("Invalid UNO content entry.");
                    zip.putNextEntry(new ZipEntry(PREFIX+name));
                    final byte[] patch=LocalUnoMenuAudio.quietMenuBytes(path,name);
                    MessageDigest hash=MessageDigest.getInstance("SHA-256");
                    long size=0;
                    try(InputStream in=patch==null?Files.newInputStream(path):new ByteArrayInputStream(patch)) {
                        byte[] buf=new byte[65536];
                        for(int n;(n=in.read(buf))>=0;) {
                            if((total+=n)>MAX_CONTENT) throw new IOException("UNO content exceeds the local package limit.");
                            size+=n; hash.update(buf,0,n); zip.write(buf,0,n);
                        }
                    }
                    if(size==0) throw new IOException("Empty UNO content file.");
                    zip.closeEntry();
                    index.append(hex(hash.digest())).append('\t').append(size).append('\t').append(name).append('\n');
                }
            }
        }
        zip.putNextEntry(new ZipEntry(PREFIX+"manifest.tsv"));
        zip.write(index.toString().getBytes(StandardCharsets.US_ASCII));
        zip.closeEntry();
    }

    private static void stored(ZipOutputStream zip,Counting out,String name,InputStream payload,
                               long size,long crc,int align) throws IOException {
        int len=name.length();
        long at=out.written+30+len;
        ZipEntry entry=new ZipEntry(name);
        // A date safely inside the ZIP DOS date range avoids timestamp extras.
        entry.setTime(946684800000L);
        entry.setMethod(ZipEntry.STORED);
        entry.setSize(size); entry.setCompressedSize(size); entry.setCrc(crc);
        if(at%align!=0) {
            int padding=(int)((align-(at+6)%align)%align);
            ByteBuffer field=ByteBuffer.allocate(6+padding).order(ByteOrder.LITTLE_ENDIAN);
            field.putShort((short)0xd935).putShort((short)(padding+2)).putShort((short)align);
            entry.setExtra(field.array());
        }
        zip.putNextEntry(entry);
        if(out.written%align!=0) throw new IOException("APK member alignment failed.");
        byte[] buf=new byte[65536]; long copied=0;
        for(int n;(n=payload.read(buf))>=0;) {
            if((copied+=n)>size) throw new IOException("APK input changed during packaging.");
            zip.write(buf,0,n);
        }
        if(copied!=size) throw new IOException("APK input changed during packaging.");
        zip.closeEntry();
    }

    static String hex(byte[] bytes) {
        char[] text=new char[bytes.length*2]; final String h="0123456789abcdef";
        for(int i=0;i<bytes.length;i++) {int n=bytes[i]&255;text[i*2]=h.charAt(n>>>4);text[i*2+1]=h.charAt(n&15);}
        return new String(text);
    }

    private static boolean safeParts(String name) {
        for(String part:name.split("/",-1))
            if(part.isEmpty() || part.startsWith(".") || part.endsWith(".") || part.endsWith(" ")) return false;
        return true;
    }

    private static Scan scan(InputStream stream,long bound) throws Exception {
        CRC32 crc=new CRC32(); MessageDigest hash=MessageDigest.getInstance("SHA-256");
        byte[] buf=new byte[65536]; long size=0;
        for(int n;(n=stream.read(buf))>=0;) {
            if((size+=n)>bound) throw new IOException("UNO packaging input is too large.");
            hash.update(buf,0,n); crc.update(buf,0,n);
        }
        return new Scan(size,crc.getValue(),hash.digest());
    }
    private static final class Scan {
        final long size,crc; final byte[] hash;
        Scan(long size,long crc,byte[] hash) {this.size=size;this.crc=crc;this.hash=hash;}
    }
    private static final class Counting extends FilterOutputStream {
        long written;
        Counting(OutputStream out){super(out);}
        @Override public void write(int b)throws IOException{out.write(b);written++;}
        @Override public void write(byte[] b,int start,int n)throws IOException{out.write(b,start,n);written+=n;}
    }
}
