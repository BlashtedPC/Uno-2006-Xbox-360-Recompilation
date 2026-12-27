package com.blashted.unorecomp.setup;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.util.ArrayList;
import java.util.List;

/** Private builder prototype; call only after staging the pinned internal port template. */
final class LocalUnoCodegen {
    private static final String OLD="#define REX_IMAGE_SIZE 0x4CE000ull";
    private static final String ALIGNED="#define REX_IMAGE_SIZE 0x4D0000ull";
    private static final String BASE="#define REX_IMAGE_BASE 0x92000000ull";
    private LocalUnoCodegen() {}

    private static native String generateNative(String canonicalOwnedStage);

    static List<Path> generate(Path verifiedOwned) throws Exception {
        LocalUnoInputs.verify(verifiedOwned);
        System.loadLibrary("uno_setup_codegen");
        String detail=generateNative(verifiedOwned.toString());
        if (detail==null || !detail.isEmpty())
            throw new IOException("UNO could not translate the verified game and Title Update 5. "+(detail==null?"":detail));
        Path dir=verifiedOwned.resolve("port/generated/default");
        align(dir.resolve("uno_2006_tu5_pch.h"));
        return listSources(dir);
    }

    // File names are allowlisted from the fixed TU5 recipe, not taken from a CMake script.
    static List<Path> listSources(Path dir) throws IOException {
        if (!dir.toRealPath().equals(dir)) throw new IOException("Invalid generated directory.");
        List<Path> files=new ArrayList<>();
        add(files,dir,"uno_2006_tu5_init.cpp");
        add(files,dir,"uno_2006_tu5_register.cpp");
        for(int i=0;i<=60;i++) add(files,dir,"uno_2006_tu5_recomp."+i+".cpp");
        if (Files.exists(dir.resolve("uno_2006_tu5_recomp.61.cpp"),LinkOption.NOFOLLOW_LINKS))
            throw new IOException("The generated UNO source list didn't match this build plan.");
        return files;
    }

    private static void add(List<Path> files,Path dir,String name) throws IOException {
        Path f=dir.resolve(name);
        if (!Files.isRegularFile(f,LinkOption.NOFOLLOW_LINKS) || !f.toRealPath().equals(f)
            || Files.size(f)==0 || Files.size(f)>128L*1024*1024)
            throw new IOException("Missing or invalid translated UNO source: "+name);
        files.add(f);
    }

    static void align(Path header) throws IOException {
        if (!Files.isRegularFile(header,LinkOption.NOFOLLOW_LINKS) || !header.toRealPath().equals(header)
            || Files.size(header)>16L*1024*1024) throw new IOException("Invalid UNO image header.");
        String text=new String(Files.readAllBytes(header),StandardCharsets.ISO_8859_1);
        if (!once(text,BASE)) throw new IOException("Unexpected UNO image base.");
        if (once(text,ALIGNED) && !text.contains(OLD)) return;
        if (!once(text,OLD) || text.contains(ALIGNED)) throw new IOException("Unexpected UNO image size.");
        Path temp=Files.createTempFile(header.getParent(),".align-",".tmp");
        try {
            Files.write(temp,text.replace(OLD,ALIGNED).getBytes(StandardCharsets.ISO_8859_1));
            Files.move(temp,header,StandardCopyOption.ATOMIC_MOVE,StandardCopyOption.REPLACE_EXISTING);
        } finally { Files.deleteIfExists(temp); }
    }

    private static boolean once(String t,String s) {return t.indexOf(s)>=0 && t.indexOf(s)==t.lastIndexOf(s);}
}
