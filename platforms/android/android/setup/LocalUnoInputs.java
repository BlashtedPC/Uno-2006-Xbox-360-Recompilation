package com.blashted.unorecomp.setup;

import java.io.IOException;
import java.io.InputStream;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.Path;
import java.security.MessageDigest;

/** Private local input preparation. Never enters codegen until all five files match. */
final class LocalUnoInputs {
    private static final String BASE = "59b20f599ad6adeec432db533f05f752dc92c4c01e2f6d6c6b382dcf962221a7";
    private static final String BASE_MENU = "1f5af8ff9731b943c75f9ac0d9b204737a039cd97f29127b809332f42091f5ae";
    private static final String TU5 = "88a18cfc681d0d0c8de48378f244fe5cf4cabfad8fe467a6a65d3eae6032f645";
    private static final String TU5_MENU = "5485b240b1b9128f769217eff4a166ea0beab54365f7010be71d66071e54da54";
    private LocalUnoInputs() {}

    private static native String extract(String canonicalPrivateJob);

    static Path prepare(Path job) throws Exception {
        Path canonical=job.toRealPath();
        System.loadLibrary("uno_setup_extract");
        String detail=extract(canonical.toString());
        if (detail==null || !detail.isEmpty())
            throw new IOException("Could not extract the two UNO files. "+(detail==null?"":detail));
        Path owned=canonical.resolve("owned");
        verify(owned);
        return owned;
    }

    static void verify(Path owned) throws Exception {
        if (!owned.isAbsolute() || !owned.toRealPath().equals(owned))
            throw new IOException("Invalid private staging directory.");
        check(owned,"game/default.xex",BASE);
        check(owned,"game/Uno.xzp",BASE_MENU);
        check(owned,"update/default.xexp",TU5);
        check(owned,"update/Uno.xzp",TU5_MENU);
        check(owned,"game/default.xexp",TU5);
    }

    private static void check(Path owned,String name,String expected) throws Exception {
        Path f=owned.resolve(name);
        if (!Files.isRegularFile(f,LinkOption.NOFOLLOW_LINKS) || !f.toRealPath().equals(f) ||
            Files.size(f)>128L*1024*1024)
            throw new IOException("Missing or invalid UNO file: "+name);
        MessageDigest md=MessageDigest.getInstance("SHA-256");
        try(InputStream in=Files.newInputStream(f)) {
            byte[] buf=new byte[65536]; long total=0;
            for(int n;(n=in.read(buf))>=0;) {
                if((total+=n)>128L*1024*1024) throw new IOException("UNO file exceeds the verification limit.");
                md.update(buf,0,n);
            }
        }
        byte[] expectedBytes=new byte[32];
        for(int i=0;i<32;i++) expectedBytes[i]=(byte)Integer.parseInt(expected.substring(2*i,2*i+2),16);
        if(!MessageDigest.isEqual(md.digest(),expectedBytes)) throw new IOException("Wrong or damaged UNO file: "+name);
    }
}
