package com.blashted.unorecomp.setup;

/** Private, non-exported smoke lane. Never accepts filenames from an Intent. */
final class NativeCompilerProof {
    static { System.loadLibrary("uno_setup_compiler"); }
    private NativeCompilerProof() {}
    static native String run(String freshPrivateJob, String verifiedSysroot, String verifiedBuiltinHeaders);
}
