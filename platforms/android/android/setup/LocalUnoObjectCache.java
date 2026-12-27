package com.blashted.unorecomp.setup;

import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.nio.file.StandardOpenOption;
import java.security.MessageDigest;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Set;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;
import java.util.zip.ZipOutputStream;

/** Optional local cache of the 65 objects generated from the player's own game.
 * Never packaged in Setup or shared. A failure is a normal unwarmed build. */
final class LocalUnoObjectCache {
    private static final long MAX_OBJECT=48L*1024*1024, MAX_TOTAL=256L*1024*1024;
    private static final String INDEX="index";
    private static final Set<String> CODEGEN_METADATA=Set.of(
            "generated/default/codegen.build.stamp", "generated/default/codegen.d",
            "generated/default/codegen.partition.json", "generated/default/codegen.stamp",
            "generated/default/sources.cmake");
    private static final OutputStream DISCARD=new OutputStream() {
        @Override public void write(int value) {}
        @Override public void write(byte[] data,int start,int count) {}
    };
    private LocalUnoObjectCache() {}

    static String hex(byte[] bytes) {
        StringBuilder out=new StringBuilder(bytes.length*2);
        for(byte b:bytes) {int n=b&255;out.append(Character.forDigit(n>>>4,16));out.append(Character.forDigit(n&15,16));}
        return out.toString();
    }
    private static MessageDigest sha() throws Exception { return MessageDigest.getInstance("SHA-256"); }
    private static void field(MessageDigest digest,String value) {
        digest.update(value.getBytes(StandardCharsets.UTF_8)); digest.update((byte)0);
    }
    static String key(byte[] plan, Path compilerApk, Path port, Path runtime, Path sdk, Path sysroot, Path resource)
            throws Exception {
        MessageDigest digest=sha();
        byte[] buffer=new byte[65536];
        // Bump whenever a native compile flag or the object selection changes.
        field(digest,"uno-arm64-tu5-local-v3:exact-guest-inputs:-g0:prefix-map");
        field(digest, hex(sha().digest(plan)));
        try(ZipFile apk=new ZipFile(compilerApk.toFile())) {
            var entries=apk.stream().filter(e->!e.isDirectory()&&e.getName().startsWith("lib/arm64-v8a/"))
                .sorted(java.util.Comparator.comparing(ZipEntry::getName)).collect(java.util.stream.Collectors.toList());
            if(entries.stream().noneMatch(e->e.getName().endsWith("/libuno_setup_compiler.so")))
                throw new IOException("Missing compiler identity");
            for(ZipEntry e:entries) {
                field(digest,e.getName());
                try(InputStream in=apk.getInputStream(e)){field(digest, hex(copyDigest(in,DISCARD,MAX_TOTAL,buffer)));}
            }
        }
        // The pinned guest plan uses only generated/default and runtime include
        // roots. The 48 authored objects are never reused from this cache.
        // Reject an unexpected source/include shape and hash the whole port in
        // that case, rather than reusing an incomplete dependency key.
        Path generated=port.resolve("generated/default");
        if (canScopeGenerated(generated)) hashTree(digest,"generated",generated,buffer);
        else hashTree(digest,"port",port,buffer);
        hashTree(digest,"runtime",runtime,buffer);
        hashTree(digest,"sdk-include",sdk.resolve("include"),buffer);
        hashTree(digest,"sdl-include",sdk.resolve("thirdparty/sdl3/include-revision"),buffer);
        hashTree(digest,"sysroot",sysroot,buffer);
        hashTree(digest,"resource",resource,buffer);
        return hex(digest.digest());
    }
    private static boolean canScopeGenerated(Path generated) throws IOException {
        if (!Files.isDirectory(generated,LinkOption.NOFOLLOW_LINKS)) return false;
        var include=java.util.regex.Pattern.compile("^\\s*#\\s*include\\s+([<\"])([^>\"]+)[>\"]\\s*$");
        var directive=java.util.regex.Pattern.compile("^\\s*#\\s*(?:include|import|embed)\\b.*");
        try(var paths=Files.walk(generated)) {
            for(Path file:paths.filter(p->!Files.isDirectory(p,LinkOption.NOFOLLOW_LINKS)).collect(java.util.stream.Collectors.toList())) {
                if (!Files.isRegularFile(file,LinkOption.NOFOLLOW_LINKS)) return false;
                String name=file.getFileName().toString();
                if(CODEGEN_METADATA.contains("generated/default/"+generated.relativize(file).toString().replace('\\','/'))) continue;
                // Keep MMIO metadata in the hash; no compiler include dependency escapes it.
                if(name.equals("codegen.mmio.json") && file.getParent().equals(generated)) continue;
                if(!name.endsWith(".cpp") && !name.endsWith(".h")) return false;
                try(var lines=Files.lines(file,StandardCharsets.UTF_8)) {
                    var it=lines.iterator();
                    while(it.hasNext()) {
                        String line=it.next();
                        if(line.contains("__has_include")) return false;
                        if (!line.trim().startsWith("#")) continue;
                        if(line.matches("^\\s*#\\s*include_next\\b.*")) return false;
                        if(!directive.matcher(line).matches()) continue;
                        var match=include.matcher(line);
                        if(!match.matches()) return false;
                        String target=match.group(2);
                        if(!target.matches("[A-Za-z0-9_.-]+(?:/[A-Za-z0-9_.-]+)*") || target.contains("..")) return false;
                        if(match.group(1).equals("\"") && (!target.matches("[A-Za-z0-9_.-]+") || !Files.isRegularFile(generated.resolve(target),LinkOption.NOFOLLOW_LINKS))) return false;
                    }
                }
            }
        }
        return true;
    }
    private static void hashTree(MessageDigest d,String tag,Path path,byte[] buffer) throws Exception {
        field(d,tag);
        if (!Files.isDirectory(path,LinkOption.NOFOLLOW_LINKS)) { field(d,"absent"); return; }
        try(var paths=Files.walk(path)) {
            for(Path file:paths.filter(p->!Files.isDirectory(p,LinkOption.NOFOLLOW_LINKS)).sorted().collect(java.util.stream.Collectors.toList())) {
                if(!Files.isRegularFile(file,LinkOption.NOFOLLOW_LINKS)) throw new IOException("Unexpected dependency");
                String relative=path.relativize(file).toString().replace('\\','/');
                // Codegen's own Ninja/CMake metadata can contain per-job paths;
                // the pinned compiler invokes none of it. Hash actual sources,
                // headers, and any unknown files rather than skipping a suffix.
                if (("port".equals(tag) && CODEGEN_METADATA.contains(relative)) || ("generated".equals(tag) && CODEGEN_METADATA.contains("generated/default/"+relative))) continue;
                field(d,relative);
                try(InputStream in=Files.newInputStream(file)){field(d, hex(copyDigest(in,DISCARD,MAX_TOTAL,buffer)));}
            }
        }
    }
    private static byte[] copyDigest(InputStream in,OutputStream out,long limit,byte[] data) throws Exception {
        var md=sha();
        long size=0;
        for(int n;(n=in.read(data))!=-1;) {
            if((size+=n)>limit) throw new IOException("Local cache data is too large");
            md.update(data,0,n);
            out.write(data,0,n);
        }
        return md.digest();
    }
    static boolean restore(Path cache,String key,List<Path> outputs) {
        if(outputs.size()!=65 || key==null || !Files.isRegularFile(cache,LinkOption.NOFOLLOW_LINKS)) return false;
        ArrayList<Path> created=new ArrayList<>();
        byte[] buffer=new byte[65536];
        try {
            if(Files.size(cache)>MAX_TOTAL) return false;
            try(ZipFile zip=new ZipFile(cache.toFile())) {
                ZipEntry manifest=zip.getEntry(INDEX);
                if(zip.size()!=outputs.size()+1 || manifest==null || manifest.getSize()<65 || manifest.getSize()>8192) return false;
                String[] lines;
                try(InputStream in=zip.getInputStream(manifest)){
                    var text=new java.io.ByteArrayOutputStream();
                    copyDigest(in,text,8192,buffer);
                    lines=new String(text.toByteArray(),StandardCharsets.US_ASCII).split("\n");
                }
                if(lines.length!=outputs.size()+1 || !key.equals(lines[0])) return false;
                long used=0;
                for(int i=0;i<outputs.size();i++) {
                    ZipEntry item=zip.getEntry(i+".o");
                    Path dest=outputs.get(i);
                    if(item==null || item.getSize()<64 || item.getSize()>MAX_OBJECT ||
                       (used+=item.getSize())>MAX_TOTAL || !lines[i+1].matches("[0-9a-f]{64}")) throw new IOException("Invalid object cache");
                    try(InputStream in=zip.getInputStream(item);
                        OutputStream out=Files.newOutputStream(dest,StandardOpenOption.CREATE_NEW)) {
                        created.add(dest);  // delete only a file this restore opened exclusively
                        byte[] digest=copyDigest(in,out,item.getSize(),buffer);
                        if(!hex(digest).equals(lines[i+1])) throw new IOException("Object checksum mismatch");
                    }
                    if(Files.size(dest)!=item.getSize()) throw new IOException("Incomplete object");
                }
                return true;
            }
        } catch(Exception omitted) {
            for(Path dest:created) try { Files.deleteIfExists(dest); } catch(IOException ignored) {}
            return false;
        }
    }
    static void save(Path cache,String key,List<Path> objects) {
        if(objects.size()!=65 || key==null) return;
        Path tmp=null;
        try {
            Files.createDirectories(cache.getParent());
            tmp=Files.createTempFile(cache.getParent(),"uno-objects-",".tmp");
            StringBuilder checksums=new StringBuilder(key).append('\n');
            Set<Path> seen=new HashSet<>();
            long total=0;
            byte[] buffer=new byte[65536];
            try(ZipOutputStream zip=new ZipOutputStream(Files.newOutputStream(tmp))) {
                zip.setLevel(0); // optimize retries for time, not compression
                for(int i=0;i<objects.size();i++) {
                    Path input=objects.get(i);
                    long size=Files.size(input);
                    if(!seen.add(input) || !Files.isRegularFile(input,LinkOption.NOFOLLOW_LINKS) ||
                       size<64 || size>MAX_OBJECT || (total+=size)>MAX_TOTAL) throw new IOException("Ineligible compiler output");
                    zip.putNextEntry(new ZipEntry(i+".o"));
                    try(InputStream in=Files.newInputStream(input)){
                        checksums.append(hex(copyDigest(in,zip,size,buffer))).append('\n');
                    }
                    zip.closeEntry();
                }
                zip.putNextEntry(new ZipEntry(INDEX));
                zip.write(checksums.toString().getBytes(StandardCharsets.US_ASCII));
                zip.closeEntry();
            }
            if(Files.size(tmp)<MAX_TOTAL) Files.move(tmp,cache,StandardCopyOption.ATOMIC_MOVE,StandardCopyOption.REPLACE_EXISTING);
        } catch(Exception ignored) {
            // Cache is an optimization; completed personal APK remains valid.
        } finally {
            if(tmp!=null) try { Files.deleteIfExists(tmp); } catch(IOException ignored) {}
        }
    }
}
