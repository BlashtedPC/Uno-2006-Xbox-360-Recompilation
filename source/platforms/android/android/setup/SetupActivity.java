package com.blashted.unorecomp.setup;

import android.app.Activity;
import android.content.ActivityNotFoundException;
import android.content.ClipData;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageInfo;
import android.database.Cursor;
import android.net.Uri;
import android.os.Bundle;
import android.os.Build;
import android.provider.OpenableColumns;
import android.provider.DocumentsContract;
import android.provider.Settings;
import android.view.View;
import android.widget.Button;
import android.widget.EditText;
import android.text.InputType;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.TextView;
import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.util.Comparator;
import java.util.UUID;
import java.util.stream.Stream;

public class SetupActivity extends Activity {
    private static final int PICK_GAME=101, PICK_UPDATE=102, PICK_FOLDER=103, INSTALL_GAME=104;
    private static final String GAME_ID="com.blashted.unorecomp.android";
    private Uri game,update;
    private Run run;
    // The launcher alias can reopen over the existing Activity while its
    // build remains alive. Share only process-local application-context state.
    private static Run processRun;
    private Runnable runObserver;
    private Button chooseFolder,chooseGame,chooseUpdate,build,install,play;
    private android.app.AlertDialog prompt;
    private boolean resumed;
    private String installOffered;
    private boolean playOffered;
    private TextView status;
    private ProgressBar progress;
    private EditText pairing;
    private String deviceProblem;
    private boolean graphicsLaunchPending;

    @FunctionalInterface
    protected interface BuildAction {
        default void beforeCopy(Path root) throws IOException {}
        default void afterCopyAndBuild() {}
        void run(Context app, Path job, Path base, Path patch, Path output,
                 java.util.function.Consumer<String> progress, java.util.function.IntConsumer percent) throws IOException;
    }

    protected boolean needsPairing() { return true; }
    protected String expectedGamePackage(){ return GAME_ID; }
    protected boolean openFromCatalog() { return false; }
    protected void addPlayerActions(LinearLayout body) {}
    protected BuildAction buildAction(String text) {
        PhoneBridge.Pairing code=PhoneBridge.parse(text);
        return (app,job,base,patch,apk,progress,percent)->PhoneBridge.build(code,base,patch,apk);
    }

    private int dp(float px) { return Math.round(getResources().getDisplayMetrics().density*px); }

    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        // Keep API and ARM64 requirements. A missing Android Vulkan feature
        // declaration can be checked against the physical GPU off the UI thread.
        deviceProblem=SetupFiles.unsupportedDevice(Build.VERSION.SDK_INT,Build.SUPPORTED_64_BIT_ABIS,true);
        final boolean verifyGraphics=deviceProblem.isEmpty() &&
            !getPackageManager().hasSystemFeature("android.hardware.vulkan.version",0x00401000);
        if(verifyGraphics){
            deviceProblem="Checking this device's Vulkan graphics support...";
            graphicsLaunchPending=state==null;
        }
        // The game's Update button: download the newer Setup instead of opening the game again.
        final boolean selfUpdate=state==null && "1".equals(getIntent().getStringExtra("UNO_UPDATE"));
        final boolean tryCatalogLaunch=deviceProblem.isEmpty() && state==null && !selfUpdate;
        if(selfUpdate) graphicsLaunchPending=false;
        if (state!=null) {
            installOffered=state.getString("installOffered");
            playOffered=state.getBoolean("playOffered");
            String g=state.getString("game"),u=state.getString("update");
            game=g==null?null:Uri.parse(g); update=u==null?null:Uri.parse(u);
        }
        Object old=getLastNonConfigurationInstance();
        if(old instanceof Run) run=(Run)old;
        else {
            if(processRun==null)processRun=new Run(getApplicationContext());
            run=processRun;
        }
        processRun=run;
        if(run.selectedGame!=null)game=run.selectedGame;
        else run.selectedGame=game;
        if(run.selectedUpdate!=null)update=run.selectedUpdate;
        else run.selectedUpdate=update;
        if (state!=null && run.output==null && SetupFiles.validApkName(state.getString("apk")) &&
            Files.isRegularFile(getFilesDir().toPath().resolve("ready").resolve(state.getString("apk")),LinkOption.NOFOLLOW_LINKS)) {
            run.output=state.getString("apk");
            run.status="UNO is ready to install.";
        }
        if(state!=null && !run.running && !run.scanning) {
            run.awaitingInstall |= state.getBoolean("awaitingInstall");
            run.installed |= state.getBoolean("installed");
        }
        String pending=pendingPermissionInstall();
        if(run.output==null && pending!=null) {
            run.selfUpdate=isSetupApk(pending);
            run.output=pending;
            installOffered=pending;
            run.status="Return here after allowing installs from UNO Setup.";
        }
        // A fresh Setup process remembers nothing. Ask Android what is installed, and failing that
        // offer the APK already built, so a game that crashed at startup needs no rebuild.
        if(!selfUpdate && !run.running && !run.scanning && !run.installed && !run.awaitingInstall && run.output==null) {
            if(CatalogLaunch.isCurrentGame(this,expectedGamePackage())) {
                run.installed=true;
                run.status="UNO is installed. Use Play UNO, or build it again to repair it.";
            } else {
                run.output=builtApk();
                if(run.output!=null) run.status="UNO is ready to install.";
                else if(gameOutdated()) run.status="UNO needs updating. Your saves are kept.";
            }
        }
        ScrollView scroll=new ScrollView(this);
        LinearLayout body=new LinearLayout(this); body.setOrientation(LinearLayout.VERTICAL);
        body.setPadding(dp(24),dp(45),dp(24),dp(32)); scroll.addView(body);
        TextView heading=new TextView(this); heading.setText("Set up UNO"); heading.setTextSize(30); body.addView(heading);
        TextView info=new TextView(this);
        info.setText("Choose the folder containing your own Xbox 360 UNO package and Title Update #5, or select the two files separately. Both files stay on this device.");
        info.setTextSize(16); info.setPadding(0,dp(12),0,dp(16)); body.addView(info);
        chooseFolder=button(body,this::pickFolder);
        chooseFolder.setText("Find UNO and update in a folder");
        chooseGame=button(body,()->pick(PICK_GAME));
        chooseUpdate=button(body,()->pick(PICK_UPDATE));
        pairing=new EditText(this);
        pairing.setSingleLine(true);
        pairing.setSaveEnabled(false);
        pairing.setImportantForAutofill(View.IMPORTANT_FOR_AUTOFILL_NO);
        pairing.setInputType(InputType.TYPE_CLASS_TEXT|InputType.TYPE_TEXT_VARIATION_PASSWORD);
        pairing.setHint("Pairing code from the phone builder");
        if (needsPairing()) body.addView(pairing);
        addPlayerActions(body);
        if(selfUpdate && !run.running && !run.scanning && !run.awaitingInstall) {
            run.installed=false; run.downloadUpdate();
        } else if((game==null || update==null) && !run.running && !run.scanning && run.output==null) restoreFiles();
        TextView duration=new TextView(this);
        duration.setText("Building UNO may take a couple minutes. Keep Setup open until the build finishes.");
        duration.setTextSize(14);
        duration.setPadding(0,dp(14),0,dp(8));
        body.addView(duration);
        build=button(body,this::build); build.setText("Build UNO");
        install=button(body,this::install); install.setText("Install UNO");
        play=button(body,this::play); play.setText("Play UNO");
        progress=new ProgressBar(this,null,android.R.attr.progressBarStyleHorizontal);
        progress.setIndeterminate(true); body.addView(progress);
        status=new TextView(this); status.setTextSize(16); status.setPadding(0,dp(12),0,0); body.addView(status);
        setContentView(scroll);
        runObserver=()->runOnUiThread(this::render);
        run.observer=runObserver;
        render();
        if(tryCatalogLaunch && !run.running && !run.scanning &&
                (run.output==null || run.installed) && !run.awaitingInstall && openFromCatalog()) {
            run.installed=true;playOffered=true;
            run.status="Opening UNO. Setup will close when UNO reaches its menu.";
            render();
        }
        if(verifyGraphics)UnoDeviceProbe.query(result->{
            if(isFinishing()||isDestroyed()||run==null)return;
            if(result==UnoDeviceProbe.SUPPORTED){
                deviceProblem="";
            }else{
                graphicsLaunchPending=false;
                deviceProblem=result==UnoDeviceProbe.UNSUPPORTED ?
                    "This device does not provide a Vulkan 1.1-capable hardware GPU." :
                    "UNO could not verify Vulkan 1.1 graphics support. Force-close UNO Setup and try again, check for Android firmware updates, or use a compatible ARM64 device.";
            }
            // A result while paused still updates this Activity's status.
            // Only the resumed current observer may launch or install.
            if(resumed && run.observer==runObserver)continueReadyActions();
        });
    }

    // The newest APK kept in ready/ that is not older than this Setup, or null.
    private String builtApk() {
        java.io.File[] files=new java.io.File(getFilesDir(),"ready").listFiles();
        if(files==null) return null;
        String newest=null;
        long modified=0;
        try {
            final long setup=getPackageManager().getPackageInfo(getPackageName(),0).getLongVersionCode();
            for(java.io.File file:files) {
                if(!SetupFiles.validApkName(file.getName()) || file.lastModified()<=modified ||
                        !Files.isRegularFile(file.toPath(),LinkOption.NOFOLLOW_LINKS)) continue;
                android.content.pm.PackageInfo built=getPackageManager().getPackageArchiveInfo(file.getPath(),0);
                if(built==null) continue;
                if(getPackageName().equals(built.packageName)) { // A downloaded Setup update.
                    if(built.getLongVersionCode()<=setup) file.delete();
                    continue;
                }
                if(built.getLongVersionCode()<setup) continue;
                newest=file.getName();
                modified=file.lastModified();
            }
        } catch(android.content.pm.PackageManager.NameNotFoundException unavailable) { return null; }
        return newest;
    }

    protected final Button button(LinearLayout body,Runnable action) {
        Button b=new Button(this); b.setAllCaps(false); b.setMinHeight(dp(52));
        b.setOnClickListener(v->action.run()); body.addView(b); return b;
    }
    @Override protected void onSaveInstanceState(Bundle state) {
        super.onSaveInstanceState(state);
        if(run==null) return;
        if (game!=null) state.putString("game",game.toString());
        if (update!=null) state.putString("update",update.toString());
        if (run.output!=null) state.putString("apk",run.output);
        if(prompt==null || !prompt.isShowing()) {
            state.putString("installOffered",installOffered);
            state.putBoolean("playOffered",playOffered);
        }
        state.putBoolean("awaitingInstall",run.awaitingInstall);
        state.putBoolean("installed",run.installed);
    }
    @Override public Object onRetainNonConfigurationInstance() { return run; }
    @Override protected void onPostResume() {
        super.onPostResume();
        resumed=true;
        final boolean recovered=CatalogLaunch.resumedHandoff(this);
        if(run!=null) {
            run.observer=runObserver;
            if(recovered) {
                run.installed=CatalogLaunch.isCurrentGame(this,expectedGamePackage());
                playOffered=true;
                run.status="Setup is still available. Use Play UNO or rebuild if the game needs repair.";
            }
            if(!run.selfUpdate && run.awaitingInstall && CatalogLaunch.isCurrentGame(this,expectedGamePackage()))
                completeInstall();
            continueReadyActions();
        }
    }
    private void continueReadyActions(){
        if(!resumed||run==null||run.observer!=runObserver||isFinishing()||isDestroyed())return;
        if(deviceProblem.isEmpty() && graphicsLaunchPending){
            graphicsLaunchPending=false;
            if(!run.running && !run.scanning && (run.output==null || run.installed) &&
                    !run.awaitingInstall && openFromCatalog()){
                run.installed=true;playOffered=true;
                run.status="Opening UNO. Setup will close when UNO reaches its menu.";
                render();
                return;
            }
        }
        final String pending=pendingPermissionInstall();
        if(!needsPairing() && deviceProblem.isEmpty() && !run.running && !run.scanning &&
                !run.installed && !run.awaitingInstall && pending!=null && pending.equals(run.output) &&
                getPackageManager().canRequestPackageInstalls()){
            install();
        }else render();
    }
    @Override protected void onPause() {
        resumed=false;
        if(run!=null && run.observer==runObserver) run.observer=null;
        CatalogLaunch.pauseHandoff(this);super.onPause();
    }
    @Override protected void onDestroy() {
        if(prompt!=null) prompt.dismiss();
        if(run!=null && run.observer==runObserver) run.observer=null;
        super.onDestroy();
    }

    private void render() {
        if (isFinishing() || isDestroyed()) return;
        Run.Found found=run.takeFound();
        if (found!=null) {
            if (found.game!=null) run.selectedGame=found.game;
            if (found.update!=null) run.selectedUpdate=found.update;
        }
        game=run.selectedGame;update=run.selectedUpdate;
        chooseGame.setText(game==null?"Choose UNO game file":"UNO: "+name(game));
        chooseUpdate.setText(update==null?"Choose Title Update #5":"Update: "+name(update));
        build.setText(gameOutdated()?"Update UNO":"Build UNO");
        install.setText(run.selfUpdate?"Install update":"Install UNO");
        boolean busy=run.running || run.scanning || !deviceProblem.isEmpty();
        chooseFolder.setEnabled(!busy);
        chooseGame.setEnabled(!busy);
        chooseUpdate.setEnabled(!busy);
        pairing.setEnabled(!busy);
        build.setEnabled(!busy && game!=null && update!=null && !game.equals(update));
        if (run.running) getWindow().addFlags(android.view.WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        else getWindow().clearFlags(android.view.WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        progress.setMax(100);
        progress.setIndeterminate(run.scanning || run.percent<0);
        if(run.percent>=0) progress.setProgress(run.percent);
        progress.setVisibility(run.running || run.scanning ? View.VISIBLE : View.GONE);
        install.setVisibility(!busy && !run.installed && run.output!=null?View.VISIBLE:View.GONE);
        play.setVisibility(!busy && run.installed?View.VISIBLE:View.GONE);
        status.setText(deviceProblem.isEmpty() ? run.status : deviceProblem);
        if(!busy && resumed && !needsPairing()) showNextPrompt();
    }

    private void showNextPrompt() {
        if(prompt!=null && prompt.isShowing()) return;
        final boolean readyToPlay=run.installed;
        if(run.selfUpdate) {
            if(run.awaitingInstall || run.output==null || run.output.equals(installOffered)) return;
            installOffered=run.output;
            prompt=new android.app.AlertDialog.Builder(this).setTitle("UNO update downloaded")
                .setMessage("Install it, then tap Open to finish updating UNO.")
                .setPositiveButton("Install update",(dialog,which)->install())
                .setNegativeButton("Later",null).show();
            return;
        }
        if(!readyToPlay && run.output==null && game!=null && update!=null && !run.updateOffered && gameOutdated()) {
            run.updateOffered=true;
            prompt=new android.app.AlertDialog.Builder(this).setTitle("Update UNO")
                .setMessage("Build and install the new version from the files you chose before. Your saves are kept.")
                .setPositiveButton("Update UNO",(dialog,which)->build())
                .setNegativeButton("Later",null).show();
            return;
        }
        if(readyToPlay ? playOffered : run.awaitingInstall || run.output==null ||
                run.output.equals(installOffered)) return;
        if(readyToPlay) playOffered=true;
        else installOffered=run.output;
        prompt=new android.app.AlertDialog.Builder(this)
            .setTitle(readyToPlay?"UNO is installed":"UNO is ready to install")
            .setMessage(readyToPlay?"Open UNO (2006) and start playing.":"Install the copy of UNO you just built on this device.")
            .setPositiveButton(readyToPlay?"Play UNO":"Install UNO",(dialog,which)-> {
                if(readyToPlay) play(); else install();
            })
            .setNegativeButton("Later",null).show();
    }

    private void completeInstall() {
        savePendingPermissionInstall(null);
        run.awaitingInstall=false;
        run.installed=true;
        run.status="UNO is installed and ready to play.";
    }

    private void play() {
        if(run.installed && CatalogLaunch.isCurrentGame(this,expectedGamePackage())) {
            if(CatalogLaunch.openBuiltGame(this,expectedGamePackage())) {
                run.status="Opening UNO. Setup will close when UNO reaches its menu.";
                return;
            }
            CatalogLaunch.setupIcon(this,true);
        }
        run.status="UNO couldn’t start. You can try Play UNO again.";
        render();
    }

    private void pickFolder() {
        Intent i=new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
        i.putExtra(Intent.EXTRA_LOCAL_ONLY,true);
        i.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION|Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
        try { startActivityForResult(i,PICK_FOLDER); }
        catch (ActivityNotFoundException e) {
            run.status="Folder browsing isn't available. Choose the two files separately.";
            render();
        }
    }

    private void pick(int request) {
        Intent i=new Intent(Intent.ACTION_OPEN_DOCUMENT);
        i.addCategory(Intent.CATEGORY_OPENABLE); i.setType("*/*"); i.putExtra(Intent.EXTRA_LOCAL_ONLY,true);
        i.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION|Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
        try { startActivityForResult(i,request); }
        catch (ActivityNotFoundException e) { run.status="Android’s file picker is not available."; render(); }
    }

    @Override protected void onActivityResult(int request,int result,Intent data) {
        super.onActivityResult(request,result,data);
        if(request==INSTALL_GAME && run!=null) {
            if(run.selfUpdate) { // A successful Setup update replaces this process.
                run.awaitingInstall=false;
                run.status="The update wasn't installed. Tap Install update to try again.";
                render();
                return;
            }
            if(CatalogLaunch.isCurrentGame(this,expectedGamePackage())) completeInstall();
            else {
                run.awaitingInstall=false;
                run.status=result==RESULT_OK?"UNO installation couldn’t be verified.":"UNO wasn’t installed. Tap Install UNO to try again.";
            }
            render();
            return;
        }
        if (result!=RESULT_OK || data==null ||
            (request!=PICK_GAME && request!=PICK_UPDATE && request!=PICK_FOLDER)) return;
        Uri u=data.getData();
        if (u==null || !"content".equals(u.getScheme())) return;
        if (request==PICK_FOLDER) {
            if (!DocumentsContract.isTreeUri(u)) return;
            try { getContentResolver().takePersistableUriPermission(u,Intent.FLAG_GRANT_READ_URI_PERMISSION); }
            catch (SecurityException ignored) {}
            run.scan(u);
            return;
        }
        Uri previous=request==PICK_GAME?game:update;
        if (request==PICK_GAME) game=run.selectedGame=u; else update=run.selectedUpdate=u;
        try { getContentResolver().takePersistableUriPermission(u,Intent.FLAG_GRANT_READ_URI_PERMISSION); }
        catch (SecurityException ignored) { /* This picker grants temporary access for the current activity. */ }
        if (previous!=null && !previous.equals(game) && !previous.equals(update))
            try { getContentResolver().releasePersistableUriPermission(previous,Intent.FLAG_GRANT_READ_URI_PERMISSION); }
            catch (SecurityException ignored) {}
        savePendingPermissionInstall(null);
        run.output=null;
        run.status=game!=null && game.equals(update)?"Choose a different file for the Title Update.":"";
        render();
    }

    private String name(Uri uri) {
        try (Cursor c=getContentResolver().query(uri,new String[]{OpenableColumns.DISPLAY_NAME},null,null,null)) {
            if (c!=null && c.moveToFirst() && c.getString(0)!=null) return c.getString(0);
        } catch (RuntimeException ignored) {}
        return "File selected";
    }

    private void build() {
        if (!deviceProblem.isEmpty() || run.running || run.scanning || game==null || update==null || game.equals(update)) return;
        try {
            BuildAction action=buildAction(needsPairing()?pairing.getText().toString():"");
            savePendingPermissionInstall(null);
            run.installed=false;
            run.awaitingInstall=false;
            playOffered=false;
            installOffered=null;
            run.start(game,update,action,expectedGamePackage());
        } catch (IllegalArgumentException e) {
            run.status=e.getMessage();
        }
        render();
    }

    private void install() {
        String output=run.output;
        if (!SetupFiles.validApkName(output)) return;
        if (!getPackageManager().canRequestPackageInstalls()) {
            prompt=new android.app.AlertDialog.Builder(this)
                .setTitle("Allow UNO Setup to install UNO")
                .setMessage("In Android Settings, choose Always allow (or turn on Allow from this source). Then press Back to return. If you go Home, reopen UNO Setup. Your install will continue automatically.")
                .setPositiveButton("Open Settings",(dialog,which)->requestInstallPermission(output))
                .setNegativeButton("Later",null).show();
            return;
        }
        savePendingPermissionInstall(null);
        Uri apk=new Uri.Builder().scheme("content").authority(ReadyApkProvider.AUTHORITY).appendPath(output).build();
        Intent i=new Intent(Intent.ACTION_VIEW);
        i.setDataAndType(apk,ReadyApkProvider.MIME);
        i.setClipData(ClipData.newRawUri("UNO.apk",apk));
        i.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
        i.putExtra(Intent.EXTRA_RETURN_RESULT,true);
        try {
            run.awaitingInstall=true;
            startActivityForResult(i,INSTALL_GAME);
        } catch (ActivityNotFoundException | SecurityException e) {
            run.awaitingInstall=false;
            run.status="Android couldn't open its package installer.";
            render();
        }
    }

    private void requestInstallPermission(String output) {
        if(run==null || !output.equals(run.output) || !SetupFiles.validApkName(output)) return;
        if(getPackageManager().canRequestPackageInstalls()) { install(); return; }
        savePendingPermissionInstall(output);
        run.status="Choose Always allow in Android Settings, then return to UNO Setup.";
        try {
            startActivity(new Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES,
                Uri.parse("package:"+getPackageName())));
        } catch(ActivityNotFoundException | SecurityException e) {
            savePendingPermissionInstall(null);
            run.status="Android couldn’t open install permission settings. Open App Info for UNO Setup and look for Install unknown apps.";
            render();
        }
    }

    private boolean gameOutdated() {
        try {
            return getPackageManager().getPackageInfo(expectedGamePackage(),0).getLongVersionCode()
                < getPackageManager().getPackageInfo(getPackageName(),0).getLongVersionCode();
        } catch (android.content.pm.PackageManager.NameNotFoundException absent) { return false; }
    }

    private boolean isSetupApk(String name) {
        android.content.pm.PackageInfo apk=getPackageManager().getPackageArchiveInfo(
            new java.io.File(new java.io.File(getFilesDir(),"ready"),name).getPath(),0);
        return apk!=null && getPackageName().equals(apk.packageName);
    }

    /** The picker grants are persistent, so an update doesn't ask for the files again. */
    private void restoreFiles() {
        final var held=new java.util.ArrayList<>(getContentResolver().getPersistedUriPermissions());
        held.sort((a,b)->Long.compare(b.getPersistedTime(),a.getPersistedTime()));
        Uri one=null,two=null;
        for(var grant:held) {
            Uri u=grant.getUri();
            if(!grant.isReadPermission()) continue;
            if(DocumentsContract.isTreeUri(u)) { run.scan(u); return; }
            try {
                SetupFiles.InputKind kind=SetupFiles.classify(getContentResolver().openInputStream(u),-1);
                if(kind==SetupFiles.InputKind.UNO && one==null) one=u;
                else if(kind==SetupFiles.InputKind.TITLE_UPDATE && two==null) two=u;
            } catch (IOException | RuntimeException moved) { /* The player can pick it again. */ }
        }
        if(game==null) game=run.selectedGame=one;
        if(update==null) update=run.selectedUpdate=two;
    }

    private String pendingPermissionInstall() {
        var state=getSharedPreferences("unoInstallResume",MODE_PRIVATE);
        if(!getApplicationInfo().sourceDir.equals(state.getString("source",null))) return null;
        String output=state.getString("apk",null);
        return SetupFiles.validApkName(output) && Files.isRegularFile(
            getFilesDir().toPath().resolve("ready").resolve(output),LinkOption.NOFOLLOW_LINKS) ? output:null;
    }

    private void savePendingPermissionInstall(String output) {
        var state=getSharedPreferences("unoInstallResume",MODE_PRIVATE).edit();
        if(output==null) state.clear();
        else state.putString("source",getApplicationInfo().sourceDir).putString("apk",output);
        state.commit(); // Persist before leaving the activity, even if Android reclaims Setup.
    }

    private static final class Run {
        final Context ctx;
        volatile Runnable observer;
        volatile boolean running,scanning;
        volatile Uri selectedGame,selectedUpdate;
        boolean awaitingInstall,installed,updateOffered;
        volatile boolean selfUpdate;

        /** Fetches this release's Setup APK. Android only installs it over ours if the signature matches. */
        void downloadUpdate() {
            if (running) return;
            running=true; selfUpdate=true; output=null; percent=-1;
            report("Downloading the UNO update. Keep this screen open.");
            new Thread(()->{
                Path part=null;
                String message="Couldn't download the update. Check your connection and use Update in UNO again, "
                    +"or get it from the GitHub releases page.";
                try {
                    Path ready=Files.createDirectories(ctx.getFilesDir().toPath().resolve("ready"));
                    var release=new org.json.JSONObject(new String(read(
                        "https://api.github.com/repos/BlashtedPC/Uno-2006-Xbox-360-Recompilation/releases/latest"),
                        java.nio.charset.StandardCharsets.UTF_8));
                    String wanted="UnoRecomp-"+release.getString("tag_name")+"-android-arm64.apk", url=null;
                    var assets=release.getJSONArray("assets");
                    for(int i=0;i<assets.length();i++) {
                        var asset=assets.getJSONObject(i);
                        if(wanted.equals(asset.optString("name"))) url=asset.optString("browser_download_url");
                    }
                    if(url==null || !url.startsWith("https://github.com/BlashtedPC/")) throw new IOException("No update");
                    String id=UUID.randomUUID().toString().replace("-","")+".apk";
                    part=ready.resolve(id+".part");
                    var http=(javax.net.ssl.HttpsURLConnection)new java.net.URL(url).openConnection();
                    http.setConnectTimeout(15000); http.setReadTimeout(30000);
                    long total=http.getContentLengthLong(), done=0;
                    if(http.getResponseCode()!=200 || total<=0 || total>(1L<<30)) throw new IOException("Download refused");
                    try(var in=http.getInputStream(); var out=Files.newOutputStream(part)) {
                        byte[] buffer=new byte[1<<16];
                        for(int n;(n=in.read(buffer))>0;) {
                            out.write(buffer,0,n); done+=n;
                            int now=(int)(done*100/total);
                            if(now!=percent) { percent=now; report(status); }
                        }
                    } finally { http.disconnect(); }
                    if(done!=total) throw new IOException("Incomplete download");
                    var pm=ctx.getPackageManager();
                    var apk=pm.getPackageArchiveInfo(part.toString(),0);
                    if(apk==null || !ctx.getPackageName().equals(apk.packageName)) throw new IOException("Not UNO Setup");
                    if(apk.getLongVersionCode()<=pm.getPackageInfo(ctx.getPackageName(),0).getLongVersionCode()) {
                        message="UNO Setup is already up to date.";
                        selfUpdate=false;
                    } else {
                        Files.move(part,ready.resolve(id),StandardCopyOption.ATOMIC_MOVE);
                        output=id;
                        message="The update is ready to install.";
                    }
                } catch (Exception failed) {
                    android.util.Log.w("UNOSetup","Update download failed.",failed);
                } finally {
                    if(part!=null) try { Files.deleteIfExists(part); } catch (IOException ignored) {}
                    percent=-1;
                    running=false;
                    report(message);
                }
            },"UNO update").start();
        }

        private static byte[] read(String url) throws IOException {
            var http=(javax.net.ssl.HttpsURLConnection)new java.net.URL(url).openConnection();
            http.setConnectTimeout(15000); http.setReadTimeout(15000);
            try(var in=http.getInputStream(); var out=new java.io.ByteArrayOutputStream()) {
                byte[] buffer=new byte[8192];
                for(int n;(n=in.read(buffer))>0;) {
                    if(out.size()+n>(1<<20)) throw new IOException("Release listing too large");
                    out.write(buffer,0,n);
                }
                return out.toByteArray();
            } finally { http.disconnect(); }
        }
        volatile String status="",output; volatile int percent=-1;
        private Found found;

        static final class Found {
            final Uri game,update;
            Found(Uri game,Uri update) { this.game=game; this.update=update; }
        }

        synchronized Found takeFound() {
            Found result=found;
            found=null;
            return result;
        }
        private synchronized void setFound(Uri game,Uri update) { found=new Found(game,update); }
        Run(Context context) { ctx=context; }
        void report(String message) {
            status=message;
            Runnable fn=observer; if (fn!=null) fn.run();
        }
        void scan(Uri tree) {
            if (scanning || running) return;
            scanning=true;
            output=null;
            report("Looking for UNO and its title update in that folder.");
            new Thread(()->{
                String message="Couldn't read that folder. You can pick the files separately.";
                try {
                    var resolver=ctx.getContentResolver();
                    // Read immediate children of the granted folder only. Unrelated
                    // file contents are never copied out of the picker location.
                    Uri children=DocumentsContract.buildChildDocumentsUriUsingTree(
                            tree,DocumentsContract.getTreeDocumentId(tree));
                    String[] columns={DocumentsContract.Document.COLUMN_DOCUMENT_ID,
                        DocumentsContract.Document.COLUMN_MIME_TYPE,DocumentsContract.Document.COLUMN_SIZE};
                    Uri game=null,update=null;
                    boolean multipleGames=false,multipleUpdates=false;
                    int seen=0;
                    try (Cursor cursor=resolver.query(children,columns,null,null,null)) {
                        if (cursor==null) throw new IOException("Could not list the files.");
                        while (cursor.moveToNext()) {
                            if (++seen>256) throw new IOException(
                                "This folder has too many items. Choose a smaller folder or pick both files separately.");
                            if (DocumentsContract.Document.MIME_TYPE_DIR.equals(cursor.getString(1))) continue;
                            long size=cursor.isNull(2)?-1:cursor.getLong(2);
                            if (size>=0 && (size<0x3ad || size>SetupFiles.MAX_GAME)) continue;
                            Uri doc=DocumentsContract.buildDocumentUriUsingTree(tree,cursor.getString(0));
                            SetupFiles.InputKind kind;
                            try { kind=SetupFiles.classify(resolver.openInputStream(doc),size); }
                            catch (IOException | SecurityException ignored) { continue; }
                            if (kind==SetupFiles.InputKind.UNO) {
                                if (game==null) game=doc;
                                else if (!doc.equals(game)) multipleGames=true;
                            } else if (kind==SetupFiles.InputKind.TITLE_UPDATE) {
                                if (update==null) update=doc;
                                else if (!doc.equals(update)) multipleUpdates=true;
                            }
                        }
                    }
                    setFound(multipleGames?null:game,multipleUpdates?null:update);
                    if (multipleGames || multipleUpdates)
                        message="More than one UNO game or update package was found. Pick the correct files below.";
                    else if (game!=null && update!=null)
                        message="Found both packages. Setup will verify the exact game and Title Update 5 before building.";
                    else if (game!=null || update!=null)
                        message="Found one package. Choose the missing file below.";
                    else
                        message="No UNO packages were found in this folder. Try a subfolder or choose the files separately.";
                } catch (IOException | RuntimeException e) {
                    if (e instanceof IOException && e.getMessage()!=null) message=e.getMessage();
                } finally {
                    scanning=false;
                    report(message);
                }
            },"UNO file scan").start();
        }

        void start(Uri game,Uri update,BuildAction action,String gameId) {
            if (running) return;
            running=true; output=null; percent=-1; selfUpdate=false;
            report("Reading your two files…");
            new Thread(()->{
                Path job=null;
                SetupBuildLease lease=null;
                String message="Build did not finish.";
                try {
                    Path root=ctx.getFilesDir().toPath(), ready=Files.createDirectories(root.resolve("ready"));
                    lease=SetupBuildLease.acquire(root);
                    // A force-closed prior Setup may have left its private job.
                    // Reclaim only our marked work before measuring free space.
                    if(lease.cleanupAbandoned()>0)
                        report("Recovered unfinished UNO Setup work. Reading your two files.");
                    action.beforeCopy(root);
                    job=lease.newJob();
                    Path base=job.resolve("uno.stfs"),patch=job.resolve("tu5.stfs"),apk=job.resolve("UNO.apk");
                    SetupFiles.copy(ctx.getContentResolver().openInputStream(game),base,SetupFiles.MAX_GAME);
                    SetupFiles.copy(ctx.getContentResolver().openInputStream(update),patch,SetupFiles.MAX_UPDATE);
                    report("Checking your files and building UNO. Keep this screen open.");
                    action.run(ctx,job,base,patch,apk,this::report,
                        value->{percent=value; report(status);});
                    SetupFiles.checkApk(apk);
                    PackageInfo info=ctx.getPackageManager().getPackageArchiveInfo(apk.toString(),0);
                    if (info==null || !gameId.equals(info.packageName))
                        throw new IOException("The completed APK is not the UNO game.");
                    String id=UUID.randomUUID().toString().replace("-","")+".apk";
                    Files.move(apk,ready.resolve(id),StandardCopyOption.ATOMIC_MOVE);
                    output=id;
                    // Only after a new personal APK is safely in ready/. Keep
                    // the latest rollback and any pending installer URI.
                    var resume=ctx.getSharedPreferences("unoInstallResume",Context.MODE_PRIVATE);
                    String pending=ctx.getApplicationInfo().sourceDir.equals(resume.getString("source",null))
                        ? resume.getString("apk",null) : null;
                    try {SetupReadyRetention.prune(ready.toRealPath(),id,pending);}
                    catch(IOException|SecurityException ignored) {}
                    message="UNO is ready to install.";
                } catch (IOException | SecurityException e) {
                    message=e.getMessage()!=null?e.getMessage():"Could not read or build those files.";
                } finally {
                    if (job!=null) {
                        try (Stream<Path> files=Files.walk(job)) {
                            files.sorted(Comparator.reverseOrder()).forEach(p->{
                                try { Files.deleteIfExists(p); } catch (IOException ignored) {}
                            });
                        } catch (IOException ignored) {}
                    }
                    if(lease!=null) {
                        try {lease.close();} catch(IOException ignored) {}
                    }
                    action.afterCopyAndBuild();
                    running=false;
                    report(message);
                }
            },"UNO setup").start();
        }
    }
}




