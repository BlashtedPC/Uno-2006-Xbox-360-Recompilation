package com.blashted.unorecomp.setup;

import java.io.IOException;
import java.nio.file.DirectoryStream;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.Comparator;
import java.util.HashSet;
import java.util.List;
import java.util.Set;

/** Retain current and previous private generated install APK, plus a pending receiver target. */
final class SetupReadyRetention {
    private SetupReadyRetention(){}
    private static boolean generatedName(String n){return n!=null && n.matches("[a-f0-9]{32}\\.apk");}
    private static final class Entry {
        final Path file; final long time;
        Entry(Path p,long t){file=p;time=t;}
    }
    static int prune(Path ready,String current,String pending) throws IOException {
        if(!generatedName(current) || !Files.isDirectory(ready,LinkOption.NOFOLLOW_LINKS) ||
            Files.isSymbolicLink(ready)||!ready.toRealPath().equals(ready)) return 0;
        Path newest=ready.resolve(current);
        if(!Files.isRegularFile(newest,LinkOption.NOFOLLOW_LINKS) || Files.isSymbolicLink(newest))return 0;
        List<Entry> entries=new ArrayList<>();
        try(DirectoryStream<Path> files=Files.newDirectoryStream(ready,"*.apk")){
            for(Path f:files){
                String name=f.getFileName().toString();
                if(!generatedName(name) || !Files.isRegularFile(f,LinkOption.NOFOLLOW_LINKS)||Files.isSymbolicLink(f))continue;
                entries.add(new Entry(f,Files.getLastModifiedTime(f,LinkOption.NOFOLLOW_LINKS).toMillis()));
            }
        }
        entries.sort(Comparator.<Entry>comparingLong(e->e.time).reversed().thenComparing(e->e.file.getFileName().toString()));
        Set<String> keep=new HashSet<>();
        keep.add(current);
        for(Entry entry:entries){
            String name=entry.file.getFileName().toString();
            if(!name.equals(current)){keep.add(name);break;}
        }
        if(generatedName(pending))keep.add(pending);
        int removed=0;
        for(Entry entry:entries){
            Path f=entry.file;String name=f.getFileName().toString();
            if(keep.contains(name)||!ready.equals(f.getParent())||Files.isSymbolicLink(f)||!Files.isRegularFile(f,LinkOption.NOFOLLOW_LINKS))continue;
            try{if(Files.deleteIfExists(f))removed++;}catch(IOException ignored){}
        }
        return removed;
    }
}
