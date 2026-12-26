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
    private Button chooseFolder,chooseGame,chooseUpdate,build,install,play;
    private android.app.AlertDialog prompt;
    private boolean resumed;
    private String installOffered;
    private boolean playOffered;
    private TextView status;
    private ProgressBar progress;
    private EditText pairing;
    private String deviceProblem;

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
        deviceProblem=SetupFiles.unsupportedDevice(Build.VERSION.SDK_INT,Build.SUPPORTED_64_BIT_ABIS,
            getPackageManager().hasSystemFeature("android.hardware.vulkan.version",0x00401000));
        if (deviceProblem.isEmpty() && state==null && openFromCatalog()) return;
        if (state!=null) {
            installOffered=state.getString("installOffered");
            playOffered=state.getBoolean("playOffered");
            String g=state.getString("game"),u=state.getString("update");
            game=g==null?null:Uri.parse(g); update=u==null?null:Uri.parse(u);
        }
        Object old=getLastNonConfigurationInstance();
        run=old instanceof Run ? (Run)old : new Run(getApplicationContext());
        if (state!=null && run.output==null && SetupFiles.validApkName(state.getString("apk")) &&
            Files.isRegularFile(getFilesDir().toPath().resolve("ready").resolve(state.getString("apk")),LinkOption.NOFOLLOW_LINKS)) {
            run.output=state.getString("apk");
            run.status="UNO is ready to install.";
        }
        if(state!=null) {
            run.awaitingInstall |= state.getBoolean("awaitingInstall");
            run.installed |= state.getBoolean("installed");
            run.autoConsidered |= state.getBoolean("autoConsidered");
            run.autoInstall |= state.getBoolean("autoInstall") && run.output!=null;
        }
        String pending=pendingPermissionInstall();
        if(run.output==null && pending!=null) {
            run.output=pending;
            installOffered=pending;
            run.status="Return here after allowing installs from UNO Setup.";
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
        TextView duration=new TextView(this);
        duration.setText("Building UNO may take several minutes. Keep Setup open until the build finishes.");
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
        run.observer=()->runOnUiThread(this::render);
        render();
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
        state.putBoolean("autoConsidered",run.autoConsidered);
        state.putBoolean("autoInstall",run.autoInstall);
    }
    @Override public Object onRetainNonConfigurationInstance() { return run; }
    @Override protected void onPostResume() {
        super.onPostResume();
        resumed=true;
        if(run!=null) {
            if(run.awaitingInstall && CatalogLaunch.isCurrentGame(this,expectedGamePackage()))
                completeInstall();
            final String pending=pendingPermissionInstall();
            if(!needsPairing() && deviceProblem.isEmpty() && !run.running && !run.scanning &&
                 !run.installed && !run.awaitingInstall && pending!=null && pending.equals(run.output) &&
                 getPackageManager().canRequestPackageInstalls()) {
                install();
            } else {
                if(!needsPairing() && deviceProblem.isEmpty() && !run.autoConsidered &&
                   !run.running && !run.scanning && !run.awaitingInstall && !run.installed &&
                   run.output==null) {
                    run.autoConsidered=true;
                    if(CatalogLaunch.hasOlderTrustedGame(this,expectedGamePackage())) run.findUpdateInputs();
                }
                render();
            }
        }
    }
    @Override protected void onPause() {resumed=false;super.onPause();}
    @Override protected void onDestroy() {
        if(prompt!=null) prompt.dismiss();
        if(run!=null) run.observer=null;
        super.onDestroy();
    }

    private void render() {
        if (isFinishing() || isDestroyed()) return;
        UpdateInputs.Pair previous=resumed?run.takeAutoInputs():null;
        if(previous!=null) {
            game=previous.game;
            update=previous.update;
            startBuild(true);
            return;
        }
        Run.Found found=run.takeFound();
        if (found!=null) {
            if (found.game!=null) game=found.game;
            if (found.update!=null) update=found.update;
        }
        chooseGame.setText(game==null?"Choose UNO game file":"UNO: "+name(game));
        chooseUpdate.setText(update==null?"Choose Title Update #5":"Update: "+name(update));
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
        if(!busy && resumed && !needsPairing()) {
            if(run.autoInstall && run.output!=null && !run.awaitingInstall && !run.installed) {
                run.autoInstall=false; // No re-prompt loop after cancel or failure.
                if(getPackageManager().canRequestPackageInstalls()) {
                    installOffered=run.output;
                    install(); // Android still owns the final confirmation.
                    return;
                }
            }
            showNextPrompt();
        }
    }

    private void showNextPrompt() {
        if(prompt!=null && prompt.isShowing()) return;
        final boolean readyToPlay=run.installed;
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
        if(!needsPairing()) CatalogLaunch.setupIcon(this,false);
    }

    private void play() {
        if(run.installed && CatalogLaunch.isCurrentGame(this,expectedGamePackage())) {
            CatalogLaunch.setupIcon(this,false);
            if(CatalogLaunch.openBuiltGame(this,expectedGamePackage())) return;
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
        if (request==PICK_GAME) game=u; else update=u;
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

    private void build() { startBuild(false); }

    private void startBuild(boolean automatic) {
        if (!deviceProblem.isEmpty() || run.running || run.scanning || game==null || update==null || game.equals(update)) return;
        try {
            BuildAction action=buildAction(needsPairing()?pairing.getText().toString():"");
            savePendingPermissionInstall(null);
            run.installed=false;
            run.awaitingInstall=false;
            playOffered=false;
            installOffered=null;
            run.autoInstall=automatic;
            run.start(game,update,action,expectedGamePackage(),!needsPairing(),automatic);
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
        boolean awaitingInstall,installed,autoConsidered,autoInstall;
        private UpdateInputs.Pair autoInputs;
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

        synchronized UpdateInputs.Pair takeAutoInputs() {
            if(scanning) return null;
            UpdateInputs.Pair result=autoInputs;
            autoInputs=null;
            return result;
        }

        void findUpdateInputs() {
            scanning=true;
            report("Finding the UNO files you previously selected.");
            new Thread(()->{
                UpdateInputs.Pair pair=null;
                try { pair=UpdateInputs.restore(ctx); }
                catch(RuntimeException unavailable) { /* Manual picker remains available. */ }
                synchronized(this) { autoInputs=pair; scanning=false; }
                report(pair!=null?"Preparing the UNO update.":"Choose your UNO game and Title Update #5 to finish updating.");
            },"UNO update inputs").start();
        }

        void start(Uri game,Uri update,BuildAction action,String gameId,boolean remember,boolean automatic) {
            if (running) return;
            running=true; output=null; percent=-1;
            report(automatic?"Updating UNO using your previous files.":"Reading your two files.");
            new Thread(()->{
                Path job=null;
                String message="Build did not finish.";
                try {
                    Path root=ctx.getFilesDir().toPath(), ready=Files.createDirectories(root.resolve("ready"));
                    action.beforeCopy(root);
                    job=Files.createTempDirectory(root,"build-");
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
                    if(remember) UpdateInputs.remember(ctx,game,update);
                    output=id;
                    message=automatic?"UNO is ready to update.":"UNO is ready to install.";
                } catch (IOException | SecurityException e) {
                    message=e.getMessage()!=null?e.getMessage():"Could not read or build those files.";
                    if(automatic) message+=" Choose the files again or tap Build UNO to retry.";
                } finally {
                    if (job!=null) {
                        try (Stream<Path> files=Files.walk(job)) {
                            files.sorted(Comparator.reverseOrder()).forEach(p->{
                                try { Files.deleteIfExists(p); } catch (IOException ignored) {}
                            });
                        } catch (IOException ignored) {}
                    }
                    action.afterCopyAndBuild();
                    running=false;
                    report(message);
                }
            },"UNO setup").start();
        }
    }
}


