package com.blashted.unorecomp.android;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;

/** Stable launcher independent of the process that owns SDL and guest exit. */
public final class GameEntryActivity extends Activity {
    @Override protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        if (savedInstanceState == null) {
            Intent game = new Intent(this, UnoActivity.class)
                .addFlags(Intent.FLAG_ACTIVITY_CLEAR_TOP | Intent.FLAG_ACTIVITY_SINGLE_TOP);
            if ("1".equals(getIntent().getStringExtra("RECOMPLAUNCHER")))
                game.putExtra("RECOMPLAUNCHER","1");
            startActivity(game);
        }
        finish();
    }
}
