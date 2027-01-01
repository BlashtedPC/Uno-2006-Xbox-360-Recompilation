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
    // UI entry changes invalidate any delayed retirement, including a quick reopen.
    private static final java.util.concurrent.atomic.AtomicLong activityEpoch=
        new java.util.concurrent.atomic.AtomicLong();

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
            // Android accepting an Intent is not a completed game launch.
            // Close only this Setup task after the signed game returns the
            // matching one-use token from its actual home/update handoff.
            final String token=beginHandoff(setup);
            if(token!=null) launch.putExtra(SetupTaskHandoff.EXTRA,token);
            setup.startActivity(launch);
            return true;
        } catch (ActivityNotFoundException missing) {
            cancelHandoff(setup);
            return false;
        } catch (Exception identityProblem) {
            cancelHandoff(setup);
            // Leave Setup visible if the local identity/installation can't be verified.
            return false;
        }
    }

    private static android.content.SharedPreferences pending(Context c) {
        return c.getSharedPreferences("unoSetupHandoff",Context.MODE_PRIVATE);
    }
    private static String beginHandoff(Activity setup) {
        activityEpoch.incrementAndGet();
        final String token=java.util.UUID.randomUUID().toString().replace("-","");
        final boolean saved=pending(setup).edit().putString("token",token)
            .putInt("task",setup.getTaskId()).putLong("started",android.os.SystemClock.elapsedRealtime())
            .putBoolean("paused",false).commit();
        return saved?token:null;
    }
    static void cancelHandoff(Activity setup) {
        activityEpoch.incrementAndGet();
        final android.content.SharedPreferences p=pending(setup);
        if (p.getInt("task",-1)==setup.getTaskId()) p.edit().clear().apply();
    }
    static void pauseHandoff(Activity setup) {
        final android.content.SharedPreferences p=pending(setup);
        if (p.getInt("task",-1)==setup.getTaskId() && SetupTaskHandoff.tokenValid(p.getString("token",null)))
            p.edit().putBoolean("paused",true).apply();
    }
    static boolean resumedHandoff(Activity setup) {
        activityEpoch.incrementAndGet();
        final android.content.SharedPreferences p=pending(setup);
        if(p.getInt("task",-1)!=setup.getTaskId() || !p.getBoolean("paused",false))return false;
        p.edit().clear().apply();return true; // User returned to the Setup recovery UI.
    }
    static void completeHandoff(Context context,String token) {
        if(!SetupTaskHandoff.tokenValid(token))return;
        final Context app=context.getApplicationContext();
        new android.os.Handler(android.os.Looper.getMainLooper()).post(() -> {
            final android.content.SharedPreferences p=pending(app);
            final int task=p.getInt("task",-1);
            if(!SetupTaskHandoff.matches(p.getString("token",null),token,task,task,
                p.getLong("started",-1),android.os.SystemClock.elapsedRealtime(),p.getBoolean("paused",false)))return;
            final android.app.ActivityManager am=app.getSystemService(android.app.ActivityManager.class);
            if(am==null)return;
            // AppTasks are restricted to this app. Also verify base component
            // so no game task or unrelated activity is removed.
            for(android.app.ActivityManager.AppTask t:am.getAppTasks()) {
                final android.app.ActivityManager.RecentTaskInfo info=t.getTaskInfo();
                if(info==null || info.taskId!=task || info.baseIntent==null ||
                   info.baseIntent.getComponent()==null ||
                   !app.getPackageName().equals(info.baseIntent.getComponent().getPackageName()))continue;
                if(!p.edit().clear().commit())return; // Consume durably before task removal.
                try {
                    t.finishAndRemoveTask();
                    scheduleRetirement(app,activityEpoch.get(),0);
                }
                catch(RuntimeException failure){ android.util.Log.w("UNOSetup","Could not remove the recovered Setup task.",failure); }
                return;
            }
        });
    }
    /** Only reclaim this package's own native compiler heap after verified game-ready handoff.
     * Android may otherwise keep a very large LLVM heap resident as a cached process. */
    private static boolean isCachedProcess() {
        android.app.ActivityManager.RunningAppProcessInfo state=
            new android.app.ActivityManager.RunningAppProcessInfo();
        android.app.ActivityManager.getMyMemoryState(state);
        return state.importance>=android.app.ActivityManager.RunningAppProcessInfo.IMPORTANCE_CACHED;
    }
    private static void scheduleRetirement(Context app,long epoch,int attempt) {
        new android.os.Handler(android.os.Looper.getMainLooper()).postDelayed(() -> {
            try {
                final android.app.ActivityManager am=app.getSystemService(android.app.ActivityManager.class);
                if(am==null)return;
                // Any visible/reopened task or new handoff cancels reclamation.
                final String name=android.app.Application.getProcessName();
                // A still-active binder/provider client can keep Setup important. Wait
                // briefly for Android to classify the process as cached, never kill an active one.
                if(!isCachedProcess()) {
                    if(activityEpoch.get()==epoch && attempt<4)
                        scheduleRetirement(app,epoch,attempt+1);
                    return;
                }
                if(!SetupRetirementPolicy.canRetireSetup(name,app.getPackageName(),epoch,
                        activityEpoch.get(),am.getAppTasks().isEmpty(),
                        pending(app).getString("token",null)==null,
                        isCurrentGame(app,GAME),!needsRepair(app),isCachedProcess()))return;
                // Acquire only the app-private existing build lease; never stop an active build.
                try(SetupBuildLease ignored=SetupBuildLease.acquire(app.getFilesDir().toPath())) {
                    // Recheck all mutable guards after acquiring; the process can be safely cached if not idle.
                    if(!SetupRetirementPolicy.canRetireSetup(name,app.getPackageName(),epoch,
                        activityEpoch.get(),am.getAppTasks().isEmpty(),
                        pending(app).getString("token",null)==null,
                        isCurrentGame(app,GAME),!needsRepair(app),isCachedProcess()))return;
                    // Flush the already-established launcher state, not game settings or user data.
                    if(!app.getSharedPreferences("unoLauncher",Context.MODE_PRIVATE)
                        .edit().putBoolean("needsRepair",false).commit())return;
                    android.util.Log.i("UNOSetup","Game ready; retiring the idle Setup compiler process.");
                    android.os.Process.killProcess(android.os.Process.myPid());
                }
            } catch(Exception unavailable) {
                android.util.Log.i("UNOSetup","Setup process retained: it is busy or retirement is unavailable.");
            }
        },1500L);
    }

    static void cancelMatchingHandoff(Context c,String token) {
        if(!SetupTaskHandoff.tokenValid(token))return;
        final android.content.SharedPreferences p=pending(c);
        if(token.equals(p.getString("token",null))) {
            activityEpoch.incrementAndGet();
            p.edit().clear().apply();
        }
    }

    static boolean isCurrentGame(Context context,String packageId) {
        try {
            byte[] expected=LocalApkIdentity.currentCertificate();
            if (expected==null) return false;
            PackageInfo pkg=context.getPackageManager().getPackageInfo(packageId,PackageManager.GET_SIGNING_CERTIFICATES);
            final long setupVersion=context.getPackageManager()
                .getPackageInfo(context.getPackageName(),0).getLongVersionCode();
            if(pkg.getLongVersionCode() < setupVersion) return false;
            Signature[] signers=pkg.signingInfo==null ? null : pkg.signingInfo.getApkContentsSigners();
            if (signers==null || signers.length!=1 || !matches(expected,signers[0].toByteArray())) return false;

            return true;
        } catch (Exception unavailable) { return false; }
    }

    // Setup raises the flag before the game exists, and a player may never reach the menu report
    // that clears it. So it only counts against the install it was raised for.
    static boolean needsRepair(Context context) {
        final android.content.SharedPreferences p=context.getSharedPreferences("unoLauncher",Context.MODE_PRIVATE);
        return p.getBoolean("needsRepair",false) && p.getLong("repairInstall",-1)==installTime(context);
    }
    private static long installTime(Context context) {
        try { return context.getPackageManager().getPackageInfo(GAME,0).lastUpdateTime; }
        catch (PackageManager.NameNotFoundException absent) { return 0; }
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
                .putBoolean("needsRepair",visible).putLong("repairInstall",installTime(context)).apply();
        } catch (IllegalArgumentException unavailable) {
            android.util.Log.w("UNOSetup","Launcher entry could not be updated.",unavailable);
        }
    }

    static boolean matches(byte[] expected,byte[] installed) {
        return expected!=null && installed!=null && expected.length>0 &&
            MessageDigest.isEqual(expected,installed);
    }
}


