package com.blashted.unorecomp.android;

/** Isolated worker, deliberately not a default phone/TV launcher. */
public final class UnoImmersiveActivity extends UnoActivity {
    @Override protected boolean isImmersiveXrLaunch() { return true; }
}
