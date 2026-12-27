package com.blashted.unorecomp.setup;

import java.util.ArrayList;
import java.util.List;
import java.util.function.IntConsumer;

/** Process-scoped single-flight state. A timed-out vendor query cannot spawn unlimited workers. */
final class UnoDeviceProbeState {
    static final int UNKNOWN=-1, UNSUPPORTED=0, SUPPORTED=1, START=-2, WAIT=-3;
    private int cached=START;
    private boolean running;
    private final ArrayList<IntConsumer> waiting=new ArrayList<>();
    synchronized int request(IntConsumer consumer) {
        if(cached!=START)return cached;
        if(waiting.size()>=8)return UNKNOWN;
        waiting.add(consumer);
        if(running)return WAIT;
        running=true;
        return START;
    }
    synchronized List<IntConsumer> finish(int value) {
        if(cached!=START||!running)return java.util.Collections.emptyList();
        cached=value==SUPPORTED||value==UNSUPPORTED?value:UNKNOWN;
        running=false;
        ArrayList<IntConsumer> copy=new ArrayList<>(waiting);waiting.clear();
        return copy;
    }
}
