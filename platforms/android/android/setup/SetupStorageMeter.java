package com.blashted.unorecomp.setup;

import java.io.IOException;


import java.nio.file.Path;
import java.util.concurrent.Executors;
import java.util.concurrent.ScheduledExecutorService;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicLong;
import java.util.function.LongSupplier;

/** Records the highest observed drop in available internal space for a clean setup. */
final class SetupStorageMeter implements AutoCloseable {
    private final ScheduledExecutorService timer;
    private final LongSupplier usableBytes;
    private final long initial;
    private final AtomicLong peak=new AtomicLong();
    private final AtomicLong samples=new AtomicLong();

    static SetupStorageMeter start(Path privateRoot) throws IOException {
        // Android's NIO provider does not implement getFileStore.
        // Telemetry must never block the actual game build.
        return new SetupStorageMeter(()->{
            try {return new android.os.StatFs(privateRoot.toString()).getAvailableBytes();}
            catch(RuntimeException e) {return -1;}
        },true);
    }

    SetupStorageMeter(LongSupplier source,boolean sampleWhileRunning) {
        usableBytes=source; initial=source.getAsLong();
        timer=sampleWhileRunning ? Executors.newSingleThreadScheduledExecutor(r->{
            Thread t=new Thread(r,"UNO storage samples"); t.setDaemon(true); return t;
        }) : null;
        if(timer!=null) timer.scheduleWithFixedDelay(this::sample,0,250,TimeUnit.MILLISECONDS);
    }

    void sample() {
        long now=usableBytes.getAsLong();
        if(initial<0 || now<0) return;
        peak.accumulateAndGet(Math.max(0,initial-now),Math::max);
        samples.incrementAndGet();
    }

    long peakObservedBytes() {return peak.get();}
    long successfulSamples() {return samples.get();}

    @Override public void close() {
        if(timer!=null) timer.shutdownNow();
        sample();
    }
}
