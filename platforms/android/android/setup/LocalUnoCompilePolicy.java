package com.blashted.unorecomp.setup;

/** Keep cold build concurrency bounded by the actual memory available now. */
final class LocalUnoCompilePolicy {
    private static final long MIB=1024L*1024;
    private LocalUnoCompilePolicy() {}
    static int lanes(int cores,long total,long available,boolean pressure) {
        if(pressure || cores<4 || available<900*MIB) return 1;
        if(cores>=8 && total>=10240*MIB && available>=4608*MIB) return 4;
        if(cores>=6 && total>=5632*MIB && available>=2560*MIB) return 3;
        return 2;
    }
}
