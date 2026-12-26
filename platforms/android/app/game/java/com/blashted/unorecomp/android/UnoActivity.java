package com.blashted.unorecomp.android;

import org.libsdl.app.SDLActivity;
import android.util.Log;
import android.app.AlertDialog;
import android.app.UiModeManager;
import android.content.pm.PackageManager;
import android.content.res.Configuration;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.hardware.input.InputManager;
import android.view.InputDevice;
import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.provider.OpenableColumns;
import android.provider.DocumentsContract;
import java.util.LinkedHashMap;
import java.util.Map;
import android.widget.Toast;
import java.io.InputStream;
import java.io.OutputStream;
import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;

// No Play Services, storefront, or Google login. The SDL Java sources must
// come from the same pinned SDL revision as the native runtime.
public final class UnoActivity extends SDLActivity {
    private String ownedId;
    private static native void nativeSetCameraForeground(boolean active);
    private static native void nativeSetExternalInput(int mask);
    private InputManager inputManager;
    private static native boolean nativeTvRemote(int buttons);
    private volatile boolean tvMode;
    private final Handler tvHandler = new Handler(Looper.getMainLooper());
    private int tvHeld, tvPulsed, tvGeneration;
    private int tvCenterDevice = Integer.MIN_VALUE;
    private boolean tvOpenedOnHold;
    private AlertDialog tvActions;
    private final Runnable tvLongPress = () -> {
        if (tvCenterDevice == Integer.MIN_VALUE) return;
        tvOpenedOnHold = true;
        showTvActions();
    };
    private final Runnable tvReleasePulse = () -> {
        tvPulsed = 0;
        updateTvButtons(tvHeld);
    };

    @Override protected void onCreate(Bundle state) {
        final UiModeManager modes = getSystemService(UiModeManager.class);
        final PackageManager features = getPackageManager();
        tvMode = (modes != null && modes.getCurrentModeType() == Configuration.UI_MODE_TYPE_TELEVISION)
            || features.hasSystemFeature(PackageManager.FEATURE_TELEVISION)
            || features.hasSystemFeature(PackageManager.FEATURE_LEANBACK);
        Log.i("UNO","Launcher opened game activity.");
        super.onCreate(state);
        UnoUpdates.check(this);
        if (tvMode) {
            if (android.os.Build.VERSION.SDK_INT >= 33)
                getOnBackInvokedDispatcher().registerOnBackInvokedCallback(
                    android.window.OnBackInvokedDispatcher.PRIORITY_DEFAULT, () -> pulseTv(5));
            Toast.makeText(this,
                "TV remote: press Menu or hold Select for UNO actions", Toast.LENGTH_LONG).show();
        }
    }

    private boolean updateTvButtons(int buttons) {
        try { return nativeTvRemote(buttons); }
        catch (UnsatisfiedLinkError ignored) { return false; }
    }

    private void resetTvInput(boolean detach) {
        ++tvGeneration;
        tvHandler.removeCallbacks(tvLongPress);
        tvHandler.removeCallbacks(tvReleasePulse);
        tvCenterDevice = Integer.MIN_VALUE;
        tvOpenedOnHold = false;
        tvHeld = tvPulsed = 0;
        updateTvButtons(detach ? -1 : 0);
    }

    private void pulseTv(int button) {
        tvPulsed |= 1 << button;
        updateTvButtons(tvHeld | tvPulsed);
        tvHandler.removeCallbacks(tvReleasePulse);
        // The guest polls virtual gamepad state. Keep brief taps visible across
        // several frames, without changing held D-pad behavior.
        tvHandler.postDelayed(tvReleasePulse, 110);
    }

    private static boolean remoteSelect(int key) {
        return key == KeyEvent.KEYCODE_DPAD_CENTER || key == KeyEvent.KEYCODE_ENTER
            || key == KeyEvent.KEYCODE_NUMPAD_ENTER || key == KeyEvent.KEYCODE_BUTTON_SELECT;
    }
    private static boolean physicalPad(InputDevice device) {
        return device != null && (device.supportsSource(InputDevice.SOURCE_GAMEPAD)
            || device.supportsSource(InputDevice.SOURCE_JOYSTICK));
    }
    private static boolean remoteKey(KeyEvent event) {
        final InputDevice device = event.getDevice();
        if (physicalPad(device)) return false;
        if (device != null && device.getKeyboardType() == InputDevice.KEYBOARD_TYPE_ALPHABETIC
            && !event.isFromSource(InputDevice.SOURCE_DPAD)
            && !device.supportsSource(InputDevice.SOURCE_DPAD)) return false;
        return true;
    }

    @Override public boolean dispatchKeyEvent(KeyEvent event) {
        if (!tvMode || !remoteKey(event))
            return super.dispatchKeyEvent(event);
        final int key = event.getKeyCode();
        final boolean down = event.getAction() == KeyEvent.ACTION_DOWN;
        if (!down && event.getAction() != KeyEvent.ACTION_UP) return super.dispatchKeyEvent(event);
        if (remoteSelect(key)) {
            if (down && event.getRepeatCount() == 0) {
                tvCenterDevice = event.getDeviceId();
                tvOpenedOnHold = false;
                tvHandler.removeCallbacks(tvLongPress);
                tvHandler.postDelayed(tvLongPress, 540);
            } else if (!down && tvCenterDevice == event.getDeviceId()) {
                tvCenterDevice = Integer.MIN_VALUE;
                tvHandler.removeCallbacks(tvLongPress);
                if (!event.isCanceled() && !tvOpenedOnHold) pulseTv(4);
                tvOpenedOnHold = false;
            }
            return true;
        }
        if (key == KeyEvent.KEYCODE_MENU) {
            if (!down && !event.isCanceled()) showTvActions();
            return true;
        }
        final int button;
        switch (key) {
            case KeyEvent.KEYCODE_DPAD_UP: button = 0; break;
            case KeyEvent.KEYCODE_DPAD_DOWN: button = 1; break;
            case KeyEvent.KEYCODE_DPAD_LEFT: button = 2; break;
            case KeyEvent.KEYCODE_DPAD_RIGHT: button = 3; break;
            case KeyEvent.KEYCODE_BACK: button = 5; break;
            default: return super.dispatchKeyEvent(event);
        }
        final int bit = 1 << button;
        if (down && !event.isCanceled()) {
            if (button == 5) { if (event.getRepeatCount() == 0) pulseTv(button); }
            else { tvHeld |= bit; updateTvButtons(tvHeld | tvPulsed); }
        } else if (button != 5) {
            tvHeld &= ~bit;
            updateTvButtons(tvHeld | tvPulsed);
        }
        return true;
    }

    @Override public void onBackPressed() {
        if (tvMode) pulseTv(5);
        else super.onBackPressed();
    }

    @Override public boolean dispatchTouchEvent(MotionEvent event) {
        // Touch-only HUD and input must never reappear on a TV, even while
        // the remote is disconnected. Mouse input uses SDL's normal path.
        if (tvMode && event.isFromSource(InputDevice.SOURCE_TOUCHSCREEN)) return true;
        return super.dispatchTouchEvent(event);
    }

    private void showTvActions() {
        if (tvActions != null || isFinishing()) return;
        tvHeld = tvPulsed = 0;
        updateTvButtons(0);
        // Use the platform's focusable TV dialog; no touchscreen or key chord
        // required. Xbox legends match the guest's visible native prompts.
        final String[] labels = {"Pause / Resume", "RexLiveless Guide", "Call UNO (X)",
            "Challenge / Second action (Y)", "Previous blade (LB)", "Next blade (RB)", "Exit UNO"};
        tvActions = new AlertDialog.Builder(this).setTitle("UNO remote actions")
            .setItems(labels, (dialog, which) -> {
                if (which == 6) {
                    new AlertDialog.Builder(this).setTitle("Exit UNO?")
                        .setNegativeButton("Cancel", null).setPositiveButton("Exit", (d, w) -> finish())
                        .show();
                    return;
                }
                final int generation = tvGeneration;
                tvHandler.postDelayed(() -> {
                    if (generation == tvGeneration) pulseTv(which + 6);
                }, 120);
            })
            .setNegativeButton("Close", null)
            .create();
        tvActions.setOnKeyListener((dialog, key, event) -> {
            // The center press that opened this menu must not activate a row.
            if (tvOpenedOnHold && remoteSelect(key)) {
                if (event.getAction() == KeyEvent.ACTION_UP) {
                    tvOpenedOnHold = false;
                    tvCenterDevice = Integer.MIN_VALUE;
                }
                return true;
            }
            return false;
        });
        tvActions.setOnDismissListener(dialog -> {
            tvActions = null;
            tvOpenedOnHold = false;
            tvCenterDevice = Integer.MIN_VALUE;
        });
        tvActions.show();
    }
    private final InputManager.InputDeviceListener inputs = new InputManager.InputDeviceListener() {
        @Override public void onInputDeviceAdded(int id) { publishExternalInput(); }
        @Override public void onInputDeviceRemoved(int id) { publishExternalInput(); }
        @Override public void onInputDeviceChanged(int id) { publishExternalInput(); }
    };

    private void publishExternalInput() {
        int mask = 0;
        final InputManager manager = getSystemService(InputManager.class);
        if (manager != null) {
            for (int id : manager.getInputDeviceIds()) {
                final InputDevice d = manager.getInputDevice(id);
                if (d == null || d.isVirtual() || !d.isExternal()) continue;
                if (d.supportsSource(InputDevice.SOURCE_GAMEPAD) ||
                    d.supportsSource(InputDevice.SOURCE_JOYSTICK)) mask |= 1;
                if (d.supportsSource(InputDevice.SOURCE_MOUSE) ||
                    d.supportsSource(InputDevice.SOURCE_MOUSE_RELATIVE) ||
                    (d.supportsSource(InputDevice.SOURCE_KEYBOARD) &&
                     d.getKeyboardType() == InputDevice.KEYBOARD_TYPE_ALPHABETIC)) mask |= 2;
            }
        }
        try { nativeSetExternalInput(mask | (tvMode ? 5 : 0)); }
        catch (UnsatisfiedLinkError ignored) { /* Before SDL loads UNO. */ }
    }

    @Override protected void onPause() {
        if (tvMode) {
            if (tvActions != null) tvActions.dismiss();
            resetTvInput(true);
        }
        if (inputManager != null) {
            inputManager.unregisterInputDeviceListener(inputs);
            inputManager = null;
        }
        try { nativeSetCameraForeground(false); }
        catch (UnsatisfiedLinkError ignored) { /* SDL failed to load; no camera can be open. */ }
        super.onPause();
    }

    @Override public void onWindowFocusChanged(boolean focus) {
        super.onWindowFocusChanged(focus);
        if (!focus && tvMode && tvActions == null) resetTvInput(false);
    }

    @Override protected void onResume() {
        super.onResume();
        if (inputManager == null) {
            inputManager = getSystemService(InputManager.class);
            if (inputManager != null) inputManager.registerInputDeviceListener(inputs, null);
        }
        publishExternalInput();
        try { nativeSetCameraForeground(true); }
        catch (UnsatisfiedLinkError ignored) { /* SDL failed to load; camera stays unavailable. */ }
    }
    public static byte[] httpsRequest(String method,String url,String token,
                                      String type,byte[] body,int timeoutMs) {
        return UnoHttps.request(method,url,token,type,body,timeoutMs);
    }

    public float unoTopCutoutFraction() {
        final android.view.View view = getWindow().getDecorView();
        final android.view.WindowInsets insets = view.getRootWindowInsets();
        if (insets == null || view.getHeight() <= 0) return -1.0f;
        final android.view.DisplayCutout cutout = insets.getDisplayCutout();
        return cutout == null ? 0.0f : (float)cutout.getSafeInsetTop() / view.getHeight();
    }

    public boolean unoClock24Hour() {
        return android.text.format.DateFormat.is24HourFormat(this);
    }

    private static final int PICK_GUIDE_PICTURE = 6044;
    private static native void nativeUnoPicture(long id, String path, int error);
    private long pendingGuidePicture;

    public void pickUnoPicture(long id) {
        runOnUiThread(() -> {
            if (isFinishing() || isDestroyed() || pendingGuidePicture != 0) {
                nativeUnoPicture(id, null, 1);
                return;
            }
            final Intent pick = new Intent(Intent.ACTION_OPEN_DOCUMENT);
            pick.setType("image/*");
            pick.addCategory(Intent.CATEGORY_OPENABLE);
            pick.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
            pendingGuidePicture = id;
            try {
                startActivityForResult(pick, PICK_GUIDE_PICTURE);
            } catch (android.content.ActivityNotFoundException | SecurityException e) {
                pendingGuidePicture = 0;
                nativeUnoPicture(id, null, 1);
            }
        });
    }

    private void readGuidePicture(long id, Uri uri) {
        Path temporary = null;
        try {
            if (uri == null || !"content".equals(uri.getScheme()))
                throw new IOException("No readable picture");
            temporary = Files.createTempFile(getCacheDir().toPath(), "guide-picture-", ".img");
            try (InputStream in = getContentResolver().openInputStream(uri);
                 OutputStream out = Files.newOutputStream(temporary)) {
                if (in == null) throw new IOException("No picture stream");
                byte[] buffer = new byte[32768];
                int size = 0;
                for (int count; (count = in.read(buffer)) != -1;) {
                    size += count;
                    if (size > 20 * 1024 * 1024) throw new IOException("Picture too large");
                    out.write(buffer, 0, count);
                }
                if (size == 0) throw new IOException("Empty picture");
            }
            nativeUnoPicture(id, temporary.toString(), 0);
        } catch (IOException | SecurityException | IllegalArgumentException e) {
            nativeUnoPicture(id, null, 2);
        } finally {
            if (temporary != null) try { Files.deleteIfExists(temporary); } catch (IOException ignored) {}
        }
    }

    public void pickUnoImport(int kind) {
        if (kind<1 || kind>4) return;
        runOnUiThread(() -> {
            final Intent pick=new Intent(kind==4 ? Intent.ACTION_OPEN_DOCUMENT_TREE : Intent.ACTION_OPEN_DOCUMENT);
            if (kind!=4) {
                pick.setType("*/*");
                pick.addCategory(Intent.CATEGORY_OPENABLE);
            }
            pick.putExtra(Intent.EXTRA_LOCAL_ONLY,true);
            pick.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
            try { startActivityForResult(pick,6030+kind); }
            catch (android.content.ActivityNotFoundException e) { explain("No Android file picker was found."); }
        });
    }

    @Override protected void onActivityResult(int requestCode,int resultCode,Intent data) {
        super.onActivityResult(requestCode,resultCode,data);
        if (requestCode == PICK_GUIDE_PICTURE) {
            final long id = pendingGuidePicture;
            pendingGuidePicture = 0;
            if (id == 0) return;
            if (resultCode != RESULT_OK) nativeUnoPicture(id, null, 0);
            else {
                final Uri uri = data == null ? null : data.getData();
                new Thread(() -> readGuidePicture(id, uri), "UNO photo import").start();
            }
            return;
        }
        final int kind=requestCode-6030;
        if (kind<1 || kind>4 || resultCode!=RESULT_OK || data==null || data.getData()==null) return;
        final Uri uri=data.getData();
        // User-selected content grant only. No broad storage access or uploads.
        if (!"content".equals(uri.getScheme())) return;
        new Thread(() -> {
            try {
                if (kind==4) {
                    importDeckFolder(uri);
                    explain("Deck folder imported. Reopen UNO to load it.");
                    return;
                }
                String name=null;
                try (Cursor rows=getContentResolver().query(uri,new String[]{OpenableColumns.DISPLAY_NAME},null,null,null)) {
                    if (rows!=null && rows.moveToFirst()) name=rows.getString(0);
                }
                try (InputStream input=getContentResolver().openInputStream(uri)) {
                    if (input==null) throw new IOException("Unable to open the selected file.");
                    PlayerImport.add(getFilesDir().toPath().resolve("uno"),kind,name,input);
                }
                explain(kind==1?"Deck imported. Reopen UNO to load it.":
                    kind==2?"Track imported. Reopen the Custom Music menu.":"Avatar imported. Use Rescan in UNO Settings.");
            } catch (IOException | SecurityException | IllegalArgumentException e) {
                explain("Import failed: "+ e.getMessage());
            }
        },"UNO content import").start();
    }

    private void importDeckFolder(Uri uri) throws IOException {
        final String id=DocumentsContract.getTreeDocumentId(uri);
        final Uri doc=DocumentsContract.buildDocumentUriUsingTree(uri,id);
        final String name;
        try (Cursor row=getContentResolver().query(doc,new String[]{OpenableColumns.DISPLAY_NAME},null,null,null)) {
            if (row==null || !row.moveToFirst()) throw new IOException("Could not open this folder.");
            name=row.getString(0);
        }
        final Uri children=DocumentsContract.buildChildDocumentsUriUsingTree(uri,id);
        final Map<String,PlayerImport.DeckFile> files=new LinkedHashMap<>();
        try (Cursor rows=getContentResolver().query(children,new String[]{
                DocumentsContract.Document.COLUMN_DOCUMENT_ID,DocumentsContract.Document.COLUMN_DISPLAY_NAME,
                DocumentsContract.Document.COLUMN_MIME_TYPE},null,null,null)) {
            if (rows==null) throw new IOException("Could not read this folder.");
            while (rows.moveToNext()) {
                if (DocumentsContract.Document.MIME_TYPE_DIR.equals(rows.getString(2))) continue;
                final Uri file=DocumentsContract.buildDocumentUriUsingTree(uri,rows.getString(0));
                final String leaf=rows.getString(1);
                if (leaf==null || files.size()>=64 || files.containsKey(leaf))
                    throw new IOException("Invalid or too many deck files.");
                files.put(leaf,() -> {
                    final InputStream input=getContentResolver().openInputStream(file);
                    if (input==null) throw new IOException("Could not read a deck asset.");
                    return input;
                });
            }
        }
        PlayerImport.addDeck(getFilesDir().toPath().resolve("uno"),name,files);
    }

    private void explain(String text) {
        runOnUiThread(() -> Toast.makeText(this,text,Toast.LENGTH_LONG).show());
    }

    @Override protected void main() {
        publishExternalInput();
        // The SDL worker loads the built-in settings schema before the game.
        // The player's writable uno_2006.toml is separate and untouched.
        try {
            final Path home = getFilesDir().toPath().resolve("uno");
            Files.createDirectories(home);
            ownedId = OwnedContent.prepare(home, name -> getAssets().open(name));
            final Path scratch = Files.createTempFile(home, ".settings-", ".json");
            try {
                try (InputStream input = getAssets().open("recomplauncher.json");
                     OutputStream output = Files.newOutputStream(scratch)) {
                    final byte[] buf = new byte[8192];
                    int read, total = 0;
                    while ((read = input.read(buf)) >= 0) {
                        total += read;
                        if (total > 1024 * 1024) throw new IOException("Invalid UNO settings schema");
                        output.write(buf, 0, read);
                    }
                    if (total == 0) throw new IOException("Empty UNO settings schema");
                }
                Files.move(scratch, home.resolve("recomplauncher.json"),
                    StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
            } finally {
                Files.deleteIfExists(scratch);
            }
        } catch (IOException e) {
            Log.e("UNO", "Could not prepare the private UNO app data.", e);
            if (ownedId == null) {
                launcherState("gameNeedsSetup");
                final java.util.concurrent.CountDownLatch dismissed = new java.util.concurrent.CountDownLatch(1);
                runOnUiThread(() -> {
                    if (isFinishing() || isDestroyed()) { dismissed.countDown(); return; }
                    new android.app.AlertDialog.Builder(this)
                        .setTitle("UNO could not start")
                        .setMessage("UNO couldn't load the personal game files. Open UNO Setup to repair or rebuild your copy.")
                        .setPositiveButton("Close", (d, w) -> finish())
                        .setOnDismissListener(d -> dismissed.countDown()).show();
                });
                // Keep the SDL activity alive long enough to show the error.
                // Returning immediately would close the dialog with the game.
                try { dismissed.await(3, java.util.concurrent.TimeUnit.MINUTES); }
                catch(InterruptedException stop) { Thread.currentThread().interrupt(); }
                return;
            }
        }
        // Leave a working Setup entry until the SDL launch survives startup.
        // If native startup returns immediately, cancel the acknowledgement.
        final android.os.Handler launcher = new android.os.Handler(android.os.Looper.getMainLooper());
        final Runnable ready = () -> {
            if (!isDestroyed() && !isFinishing() && hasWindowFocus())
                launcherState("gameReady");
        };
        launcher.postDelayed(ready, 3000);
        Log.i("UNO","Verified game content; starting native UNO.");
        try { super.main(); }
        finally { launcher.removeCallbacks(ready); Log.i("UNO","Native UNO returned."); }
    }

    private void launcherState(String method) {
        try {
            getContentResolver().call(Uri.parse("content://com.blashted.unorecomp.setup.launcher"),
                                      method,null,null);
        } catch (RuntimeException ignored) { /* Earlier or absent Setup. */ }
    }

    @Override protected void onDestroy() {
        final boolean ended = isFinishing() && !isChangingConfigurations();
        super.onDestroy();
        // Only this detached game worker has this suffix in release manifests.
        // Don't reuse native SDL/ReX state after an activity-level finish.
        if (ended && (getPackageName()+":game").equals(android.app.Application.getProcessName()))
            android.os.Process.killProcess(android.os.Process.myPid());
    }

    @Override protected String getMainSharedObject() {
        // The local single APK stores native libraries without extracting
        // them. The Android loader resolves this library inside that APK.
        return getApplicationInfo().sourceDir + "!/lib/arm64-v8a/libuno_2006.so";
    }

    @Override protected String[] getLibraries() {
        return new String[]{"SDL3", "uno_2006"};
    }

    @Override protected String[] getArguments() {
        return new String[]{"--uno-owned-id=" + ownedId};
    }

    @Override protected String getMainFunction() {
        return "SDL_main";
    }
}

