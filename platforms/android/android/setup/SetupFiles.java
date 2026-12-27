package com.blashted.unorecomp.setup;

import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.Path;
import java.nio.file.StandardOpenOption;
import java.util.Set;
import java.util.zip.ZipFile;

/** Local input staging and a shallow output check; the worker validates and signs. */
final class SetupFiles {
    static final long MAX_GAME=128L*1024*1024;
    static final long MAX_UPDATE=64L*1024*1024;
    private static final Set<String> LIBRARIES=Set.of("libSDL3.so","libc++_shared.so","librexapp.so","librexapu-sdl3.so","librexapu.so","librexbase.so","librexfilesystem.so","librexgpu-xenos-null.so","librexgpu-xenos-vulkan.so","librexgpu.so","librexhid-sdl3.so","librexhid.so","librexkernel.so","librexppc.so","librexui-sdl3.so","librexui.so","librexxam.so","librexxbdm.so","libuno_android_xr.so","libopenxr_loader.so","libuno_2006.so");

    static String unsupportedDevice(int api, String[] abis, boolean vulkan11) {
        if (api<29) return "UNO requires Android 10 or later.";
        boolean arm64=false;
        if (abis!=null) for (String abi:abis) if ("arm64-v8a".equals(abi)) arm64=true;
        if (!arm64) return "This build needs 64-bit ARM Android; 32-bit Android devices cannot run it.";
        if (!vulkan11) return "This device does not report the Vulkan 1.1 graphics support UNO needs.";
        return "";
    }

    enum InputKind { OTHER, UNO, TITLE_UPDATE }

    /** A bounded STFS header check, not proof that the contents are genuine or TU5. */
    static InputKind classify(InputStream stream, long size) throws IOException {
        if (stream==null) return InputKind.OTHER;
        try (InputStream input=stream) {
            if (size>MAX_GAME || (size>=0 && size<0x3ad)) return InputKind.OTHER;
            byte[] buf=new byte[0x3ad];
            int offset=0;
            while (offset<buf.length) {
                int take=input.read(buf,offset,buf.length-offset);
                if (take<0) return InputKind.OTHER;
                if (take==0) {
                    int b=input.read();
                    if (b<0) return InputKind.OTHER;
                    buf[offset++]=(byte)b;
                } else offset+=take;
            }
            int magic=be32(buf,0);
            if ((magic!=0x4c495645 && magic!=0x50495253 && magic!=0x434f4e20) ||
                be32(buf,0x360)!=0x584107f3 || be32(buf,0x3a9)!=0) return InputKind.OTHER;
            long header=Integer.toUnsignedLong(be32(buf,0x340));
            if (header<0x3ad || header>MAX_GAME || (size>=0 && header>size))
                return InputKind.OTHER;
            int type=be32(buf,0x344);
            if (type==0x000d0000) return InputKind.UNO;
            if (type==0x000b0000 && (size<0 || size<=MAX_UPDATE))
                return InputKind.TITLE_UPDATE;
            return InputKind.OTHER;
        }
    }

    private static int be32(byte[] buf,int p) {
        return ((buf[p]&255)<<24)|((buf[p+1]&255)<<16)|((buf[p+2]&255)<<8)|(buf[p+3]&255);
    }

    static void copy(InputStream input, Path target, long maximum) throws IOException {
        if (input==null) throw new IOException("Android could not open that file.");
        boolean created=false;
        boolean valid=false;
        try (InputStream src=input) {
            try (OutputStream out=Files.newOutputStream(target,StandardOpenOption.CREATE_NEW,StandardOpenOption.WRITE)) {
                created=true;
                byte[] buf=new byte[65536];
                long count=0;
                for (int n; (n=src.read(buf))!=-1;) {
                    if (n==0) continue;
                    count+=n;
                    if (count>maximum) throw new IOException("That file is larger than expected.");
                    out.write(buf,0,n);
                }
                if (count==0) throw new IOException("That file is empty.");
            }
            valid=true;
        } finally {
            if (created && !valid) Files.deleteIfExists(target);
        }
    }

    static void checkApk(Path output) throws IOException {
        if (!Files.isRegularFile(output,LinkOption.NOFOLLOW_LINKS) || Files.size(output)>512L*1024*1024)
            throw new IOException("The build did not produce a valid output file.");
        try (ZipFile z=new ZipFile(output.toFile())) {
            if (z.getEntry("AndroidManifest.xml")==null || z.getEntry("classes.dex")==null ||
                z.getEntry("assets/uno-owned/manifest.tsv")==null)
                throw new IOException("The completed APK is missing required files.");
            for (String lib:LIBRARIES) {
                if (z.getEntry("lib/arm64-v8a/"+lib)==null)
                    throw new IOException("The completed APK is missing a native library.");
            }
        }
    }

    static boolean validApkName(String name) {
        return name!=null && name.matches("[0-9a-f]{32}\\.apk");
    }
}


