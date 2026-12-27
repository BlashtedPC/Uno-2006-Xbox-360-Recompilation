package com.blashted.unorecomp.setup;

import java.io.IOException;
import java.io.UncheckedIOException;
import java.nio.channels.FileChannel;
import java.nio.channels.FileLock;
import java.nio.channels.OverlappingFileLockException;
import java.nio.charset.StandardCharsets;
import java.nio.file.DirectoryStream;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.Path;
import java.nio.file.StandardOpenOption;
import java.util.Arrays;
import java.util.Comparator;
import java.util.stream.Stream;

/** Exclusive private Setup work lease. The game and ready APKs never use this lease. */
final class SetupBuildLease implements AutoCloseable {
    private static final String MARKER = ".uno-setup-generated-job";
    private static final byte[] MAGIC = "UNO-SETUP-JOB-2\n".getBytes(StandardCharsets.US_ASCII);
    private final Path root;
    private final FileChannel channel;
    private final FileLock lock;

    private SetupBuildLease(Path root,FileChannel channel,FileLock lock){
        this.root=root;this.channel=channel;this.lock=lock;
    }
    static SetupBuildLease acquire(Path path) throws IOException {
        Path root=path.toRealPath();
        if(root.equals(root.getRoot()) || !Files.isDirectory(root,LinkOption.NOFOLLOW_LINKS))
            throw new IOException("UNO Setup needs its private storage folder.");
        FileChannel channel=FileChannel.open(root.resolve("uno-build.lock"),
            StandardOpenOption.CREATE,StandardOpenOption.WRITE,LinkOption.NOFOLLOW_LINKS);
        try {
            FileLock lock=null;
            try {lock=channel.tryLock();} catch(OverlappingFileLockException busy) {}
            if(lock==null)throw new IOException("Another UNO build is already running. Return to that Setup window.");
            return new SetupBuildLease(root,channel,lock);
        } catch(IOException|RuntimeException error) {
            try {channel.close();} catch(IOException ignored) {}
            throw error;
        }
    }
    Path newJob() throws IOException {
        Path job=Files.createTempDirectory(root,"build-");
        try {
            Files.write(job.resolve(MARKER),MAGIC,StandardOpenOption.CREATE_NEW);
            return job;
        } catch(IOException error) {
            try {Files.deleteIfExists(job);} catch(IOException ignored) {}
            throw error;
        }
    }
    private boolean isMarked(Path job) throws IOException {
        Path p=job.resolve(MARKER);
        return root.equals(job.getParent()) && job.getFileName().toString().matches("build-[0-9]+") &&
            Files.isDirectory(job,LinkOption.NOFOLLOW_LINKS) && !Files.isSymbolicLink(job) &&
            Files.isRegularFile(p,LinkOption.NOFOLLOW_LINKS) && !Files.isSymbolicLink(p) &&
            Files.size(p)==MAGIC.length && Arrays.equals(Files.readAllBytes(p),MAGIC);
    }
    /** Only reclaim work trees created and marked by this Setup version. */
    int cleanupAbandoned() throws IOException {
        int cleaned=0;
        try(DirectoryStream<Path> jobs=Files.newDirectoryStream(root,"build-*")) {
            for(Path job:jobs) {
                try {
                    if(!isMarked(job))continue;
                    try(Stream<Path> paths=Files.walk(job)) {
                        paths.sorted(Comparator.reverseOrder()).forEach(p->{
                            try {Files.deleteIfExists(p);} catch(IOException e){throw new UncheckedIOException(e);}
                        });
                    }
                    cleaned++;
                } catch(IOException|UncheckedIOException ignored) {
                    // Leave any unrecognized or inaccessible work alone.
                }
            }
        }
        return cleaned;
    }
    @Override public void close() throws IOException {
        try {lock.release();} finally {channel.close();}
    }
}
