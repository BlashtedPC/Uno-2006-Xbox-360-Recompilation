package com.blashted.unorecomp.setup;

import android.content.ContentResolver;
import android.content.Context;
import android.content.UriPermission;
import android.database.Cursor;
import android.net.Uri;
import android.provider.DocumentsContract;
import java.io.IOException;
import java.util.ArrayList;
import java.util.List;

/** Reuses only inputs that Setup was already granted permanent read access to. */
final class UpdateInputs {
    private static final String PREF="unoVerifiedInputUris";
    static final class Pair {
        final Uri game, update;
        Pair(Uri game, Uri update) { this.game=game; this.update=update; }
    }

    static void remember(Context c,Uri game,Uri update) {
        try {
            List<UriPermission> grants=c.getContentResolver().getPersistedUriPermissions();
            if (!game.equals(update) && covered(grants,game) && covered(grants,update))
                c.getSharedPreferences(PREF,Context.MODE_PRIVATE).edit()
                    .putString("game",game.toString()).putString("update",update.toString()).apply();
        } catch (RuntimeException ignored) { /* The build still succeeded; the next update can ask again. */ }
    }

    static Pair restore(Context c) {
        ContentResolver resolver=c.getContentResolver();
        List<UriPermission> grants=resolver.getPersistedUriPermissions();
        var state=c.getSharedPreferences(PREF,Context.MODE_PRIVATE);
        if (state.contains("game") || state.contains("update")) {
            Uri game=parse(state.getString("game",null)), update=parse(state.getString("update",null));
            if (game==null || update==null || game.equals(update) || !covered(grants,game) || !covered(grants,update))
                return null;
            return kind(resolver,game,-1)==SetupFiles.InputKind.UNO &&
                   kind(resolver,update,-1)==SetupFiles.InputKind.TITLE_UPDATE ? new Pair(game,update):null;
        }

        // An older Setup kept the picker grants, but not the exact successful pair.
        // Migrate only a unique pair from two explicit files or a single granted folder.
        List<Uri> granted=new ArrayList<>();
        for(UriPermission p:grants) if(p.isReadPermission() && isContent(p.getUri())) {
            if(!granted.contains(p.getUri())) granted.add(p.getUri());
            if(granted.size()>2) return null;
        }
        if(granted.size()==2 && !DocumentsContract.isTreeUri(granted.get(0)) &&
                !DocumentsContract.isTreeUri(granted.get(1))) {
            Uri a=granted.get(0), b=granted.get(1);
            SetupFiles.InputKind aKind=kind(resolver,a,-1), bKind=kind(resolver,b,-1);
            if(aKind==SetupFiles.InputKind.UNO && bKind==SetupFiles.InputKind.TITLE_UPDATE) return new Pair(a,b);
            if(bKind==SetupFiles.InputKind.UNO && aKind==SetupFiles.InputKind.TITLE_UPDATE) return new Pair(b,a);
            return null;
        }
        if(granted.size()!=1 || !DocumentsContract.isTreeUri(granted.get(0))) return null;
        Uri tree=granted.get(0), game=null, update=null;
        String[] columns={DocumentsContract.Document.COLUMN_DOCUMENT_ID,
            DocumentsContract.Document.COLUMN_MIME_TYPE,DocumentsContract.Document.COLUMN_SIZE};
        try (Cursor cursor=resolver.query(DocumentsContract.buildChildDocumentsUriUsingTree(tree,
                DocumentsContract.getTreeDocumentId(tree)),columns,null,null,null)) {
            if(cursor==null) return null;
            int seen=0;
            while(cursor.moveToNext()) {
                if(++seen>256) return null;
                if(DocumentsContract.Document.MIME_TYPE_DIR.equals(cursor.getString(1))) continue;
                long size=cursor.isNull(2)?-1:cursor.getLong(2);
                if(size>=0 && (size<0x3ad || size>SetupFiles.MAX_GAME)) continue;
                Uri doc=DocumentsContract.buildDocumentUriUsingTree(tree,cursor.getString(0));
                var input=kind(resolver,doc,size);
                if(input==SetupFiles.InputKind.UNO) {
                    if(game!=null && !game.equals(doc)) return null;
                    game=doc;
                } else if(input==SetupFiles.InputKind.TITLE_UPDATE) {
                    if(update!=null && !update.equals(doc)) return null;
                    update=doc;
                }
            }
        }
        return game!=null && update!=null && !game.equals(update)?new Pair(game,update):null;
    }

    private static SetupFiles.InputKind kind(ContentResolver r,Uri uri,long size) {
        try { return SetupFiles.classify(r.openInputStream(uri),size); }
        catch(IOException | RuntimeException unavailable) { return null; }
    }
    private static boolean covered(List<UriPermission> grants,Uri uri) {
        for(UriPermission p:grants) if(p.isReadPermission()) {
            Uri existing=p.getUri();
            if(existing.equals(uri)) return true;
            if(DocumentsContract.isTreeUri(existing) && DocumentsContract.isTreeUri(uri) &&
                    java.util.Objects.equals(existing.getAuthority(),uri.getAuthority()) &&
                    DocumentsContract.getTreeDocumentId(existing).equals(DocumentsContract.getTreeDocumentId(uri))) return true;
        }
        return false;
    }
    private static boolean isContent(Uri uri) { return uri!=null && "content".equals(uri.getScheme()); }
    private static Uri parse(String text) {
        if(text==null || text.length()>8192) return null;
        Uri uri=Uri.parse(text);
        return isContent(uri)?uri:null;
    }
}

