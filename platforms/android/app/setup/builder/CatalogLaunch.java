package com.blashted.unorecomp.setup;

import android.app.Activity;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.content.Context;
import android.content.ComponentName;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.content.pm.Signature;
import java.security.MessageDigest;

/** Private catalog bootstrap prototype. First run stays in Setup; later runs open the game. */
final class CatalogLaunch {
    static final String GAME = "com.blashted.unorecomp.android";
    private static final String GAME_ACTIVITY = GAME + ".UnoActivity";
    private CatalogLaunch() {}

    // Requires a package visibility <queries> entry in the public Setup manifest.
    // No cross-app settings/file access; both paths open precisely the same game package.
    static boolean openBuiltGame(Activity setup,String packageId) {
        try {
            if (!isCurrentGame(setup,packageId)) return false;

            Intent launch = setup.getPackageManager().getLaunchIntentForPackage(packageId);
            if (launch == null) {
                launch = new Intent(Intent.ACTION_MAIN)
                    .setClassName(packageId, GAME.equals(packageId) ? GAME_ACTIVITY : GAME+".UnoActivity")
                    .addCategory(Intent.CATEGORY_LAUNCHER);
            }
            launch.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_RESET_TASK_IF_NEEDED);
            // The documented launch marker is informational. In particular no
            // incoming files, credential/session extras, callbacks or URIs are forwarded.
            if ("1".equals(setup.getIntent().getStringExtra("RECOMPLAUNCHER")))
                launch.putExtra("RECOMPLAUNCHER","1");
            setup.startActivity(launch);
            setup.finish();
            return true;
        } catch (ActivityNotFoundException missing) {
            return false;
        } catch (Exception identityProblem) {
            // Leave Setup visible if the local identity/installation can't be verified.
            return false;
        }
    }

    static boolean isCurrentGame(Context context,String packageId) {
        final long current=setupVersion(context);
        return current>0 && signedGameVersion(context,packageId)>=current;
    }

    static boolean hasOlderTrustedGame(Context context,String packageId) {
        final long installed=signedGameVersion(context,packageId);
        return installed>0 && installed<setupVersion(context);
    }

    private static long setupVersion(Context context) {
        try {
            return context.getPackageManager().getPackageInfo(context.getPackageName(),0).getLongVersionCode();
        } catch(PackageManager.NameNotFoundException | RuntimeException unavailable) { return -1; }
    }

    private static long signedGameVersion(Context context,String packageId) {
        try {
            byte[] expected=LocalApkIdentity.currentCertificate();
            if (expected==null) return -1;
            PackageInfo pkg=context.getPackageManager().getPackageInfo(packageId,PackageManager.GET_SIGNING_CERTIFICATES);
            Signature[] signers=pkg.signingInfo==null ? null : pkg.signingInfo.getApkContentsSigners();
            if (signers==null || signers.length!=1 || !matches(expected,signers[0].toByteArray())) return -1;

            return pkg.getLongVersionCode();
        } catch (Exception unavailable) { return -1; }
    }

    static boolean needsRepair(Context context) {
        return context.getSharedPreferences("unoLauncher",Context.MODE_PRIVATE).getBoolean("needsRepair",false);
    }

    static void setupIcon(Context context,boolean visible) {
        final PackageManager pm=context.getPackageManager();
        final ComponentName setup=new ComponentName(context,context.getPackageName()+".SetupInstallLauncher");
        final ComponentName play=new ComponentName(context,context.getPackageName()+".UnoPlayLauncher");
        final int on=PackageManager.COMPONENT_ENABLED_STATE_ENABLED;
        final int off=PackageManager.COMPONENT_ENABLED_STATE_DISABLED;
        final int setupState=visible?on:off, playState=visible?off:on;
        final int flags=PackageManager.DONT_KILL_APP;
        try {
            if (pm.getComponentEnabledSetting(setup)!=setupState || pm.getComponentEnabledSetting(play)!=playState) {
                if(android.os.Build.VERSION.SDK_INT>=33) 
                    pm.setComponentEnabledSettings(java.util.List.of(
                        new PackageManager.ComponentEnabledSetting(setup,setupState,flags),
                        new PackageManager.ComponentEnabledSetting(play,playState,flags)));
                else {
                    // Never leave the package with zero launchable entries:
                    // that would make Android synthesize an App Info icon.
                    pm.setComponentEnabledSetting(visible?setup:play,on,flags);
                    pm.setComponentEnabledSetting(visible?play:setup,off,flags);
                }
            }
            context.getSharedPreferences("unoLauncher",Context.MODE_PRIVATE).edit()
                .putBoolean("needsRepair",visible).apply();
        } catch (IllegalArgumentException unavailable) {
            android.util.Log.w("UNOSetup","Launcher entry could not be updated.",unavailable);
        }
    }

    static boolean matches(byte[] expected,byte[] installed) {
        return expected!=null && installed!=null && expected.length>0 &&
            MessageDigest.isEqual(expected,installed);
    }
}

