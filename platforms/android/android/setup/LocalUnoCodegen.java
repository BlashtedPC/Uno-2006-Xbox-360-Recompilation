package com.blashted.unorecomp.setup;

import java.io.IOException;
import java.io.InputStream;
import java.io.ByteArrayOutputStream;
import java.security.MessageDigest;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicReference;
import java.nio.file.StandardOpenOption;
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

    // Pin set only after the exact separately packaged GPL command-line tool is built and reviewed.
    private static final String CLI_SHA256 = "dbdd3c7e37eb95a6d0577ac930b6e5577775045dc5d192ecf6d399b1463bb913";

    private static void verifyTool(Path tool) throws Exception {
        if(!CLI_SHA256.matches("[0-9a-f]{64}") || !Files.isRegularFile(tool,LinkOption.NOFOLLOW_LINKS) ||
           !tool.toRealPath().equals(tool) || !Files.isExecutable(tool) || Files.size(tool)>128L*1024*1024)
            throw new IOException("UNO translation tool is missing or unverified. Reinstall Setup.");
        MessageDigest md=MessageDigest.getInstance("SHA-256");
        try(InputStream in=Files.newInputStream(tool)){
            byte[] buf=new byte[65536]; long total=0;
            for(int n;(n=in.read(buf))!=-1;){if((total+=n)>128L*1024*1024)throw new IOException("Invalid translation tool size.");md.update(buf,0,n);}
        }
        byte[] expected=new byte[32];for(int i=0;i<32;i++)expected[i]=(byte)Integer.parseInt(CLI_SHA256.substring(i*2,i*2+2),16);
        if(!MessageDigest.isEqual(expected,md.digest()))throw new IOException("UNO translation tool checksum mismatch.");
    }

    private static void runTool(android.content.Context context,Path owned) throws Exception {
        // Do not execute a copied binary from writable app data. The separate tool
        // is installed by Android with extractNativeLibs=true and independently pinned.
        Path lib=java.nio.file.Paths.get(context.getApplicationInfo().nativeLibraryDir).toRealPath();
        Path cli=lib.resolve("libuno_setup_rexglue_cli.so");verifyTool(cli);
        Path manifest=owned.resolve("port/uno_2006_tu5_manifest.toml");
        if(!Files.isRegularFile(manifest,LinkOption.NOFOLLOW_LINKS)||!manifest.toRealPath().equals(manifest))
            throw new IOException("Missing verified UNO translation manifest.");
        if(Files.exists(owned.resolve("port/generated/default"),LinkOption.NOFOLLOW_LINKS))
            throw new IOException("UNO translation needs a fresh output folder.");
        Path home=owned.resolve("codegen-runtime");Files.createDirectory(home);
        Path log=home.resolve("codegen.log");
        ProcessBuilder builder=new ProcessBuilder(cli.toString(),"--log-level","warn","codegen",manifest.toString(),"--threads","4");
        builder.directory(owned.toFile());builder.redirectErrorStream(true);
        var env=builder.environment();env.keySet().removeIf(k->k.startsWith("REX_")||k.startsWith("REXGLUE_"));
        env.put("HOME",home.toString());env.put("TMPDIR",home.toString());env.put("XDG_DATA_HOME",home.toString());env.put("XDG_CACHE_HOME",home.toString());env.put("LD_LIBRARY_PATH",lib.toString());env.put("NO_COLOR","1");
        Process proc=builder.start();
        ByteArrayOutputStream diagnostic=new ByteArrayOutputStream();AtomicReference<IOException> failure=new AtomicReference<>();
        Thread drain=new Thread(()->{try(InputStream in=proc.getInputStream()){
            byte[] buf=new byte[4096];for(int n;(n=in.read(buf))!=-1;){int keep=Math.min(n,65536-diagnostic.size());if(keep>0)diagnostic.write(buf,0,keep);}
        }catch(IOException e){failure.set(e);}},"UNO translation diagnostics");drain.setDaemon(true);drain.start();
        try {
            if(!proc.waitFor(180,TimeUnit.SECONDS)){proc.destroyForcibly();throw new IOException("UNO translation timed out. Restart Setup and try again.");}
            drain.join(3000);if(drain.isAlive())throw new IOException("UNO translation diagnostics did not close.");
            Files.write(log,diagnostic.toByteArray(),StandardOpenOption.CREATE_NEW);
            if(failure.get()!=null)throw new IOException("Could not capture UNO translation diagnostics.",failure.get());
            if(proc.exitValue()!=0)throw new IOException("UNO translation failed (code "+proc.exitValue()+"). See the local codegen log.");
        } finally {if(proc.isAlive())proc.destroyForcibly();if(drain.isAlive())drain.interrupt();}
    }

    static List<Path> generate(android.content.Context context,Path verifiedOwned) throws Exception {
        LocalUnoInputs.verify(verifiedOwned);
        Path assets=verifiedOwned.resolve("port/assets");
        Files.createDirectories(assets);
        Files.copy(verifiedOwned.resolve("game/default.xex"), assets.resolve("default.xex"));
        Files.copy(verifiedOwned.resolve("update/default.xexp"), assets.resolve("default.xexp"));
        runTool(context,verifiedOwned);
        Path dir=verifiedOwned.resolve("port/generated/default");
        // SDK 0.16 page-flex ABI; do not rewrite the generated image header.
        return listSources(dir);
    }

    // File names are allowlisted from the fixed TU5 recipe, not taken from a CMake script.
    static List<Path> listSources(Path dir) throws IOException {
        if (!dir.toRealPath().equals(dir)) throw new IOException("Invalid generated directory.");
        List<Path> files=new ArrayList<>();
        add(files,dir,"uno_2006_tu5_init.cpp");
        add(files,dir,"uno_2006_tu5_register.cpp");
        for(int i=0;i<=62;i++) add(files,dir,"uno_2006_tu5_recomp."+i+".cpp");
        if (Files.exists(dir.resolve("uno_2006_tu5_recomp.63.cpp"),LinkOption.NOFOLLOW_LINKS))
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
