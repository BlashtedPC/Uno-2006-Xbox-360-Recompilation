package com.blashted.unorecomp.android;

/** The Setup task is closed exactly once, only after a real game home scene
 * and a completed update check, while the live game is focused. */
final class SetupHandoff {
    enum Check { PENDING, READY, UPDATE_AVAILABLE, UNAVAILABLE }
    private boolean sent;
    boolean shouldAcknowledge(boolean nativeRunning, boolean homeSeen, boolean focused, Check check) {
        if (sent || !nativeRunning || !homeSeen || !focused ||
            check == Check.PENDING || check == Check.UPDATE_AVAILABLE) return false;
        sent = true;
        return true;
    }
    boolean complete() { return sent; }
}
