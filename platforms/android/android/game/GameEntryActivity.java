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
            final String handoff=getIntent().getStringExtra("UNO_SETUP_HANDOFF");
            if(handoff!=null && handoff.matches("[0-9a-f]{32}"))game.putExtra("UNO_SETUP_HANDOFF",handoff);
            startActivity(game);
        }
        finish();
    }
}
